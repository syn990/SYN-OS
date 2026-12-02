#include "MainWindow.h"

#include "MapView.h"
#include "Models.h"
#include "Sound.h"
#include "Syn.h"

#include <QCloseEvent>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QThread>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <zlib.h>

#include <functional>
#include <memory>

namespace {

// Every colour is a palette role, which qt6ct fills from the active SYN
// theme (see Syn.h): the same roles, used the same way, as SYN-SHELL.
const char kStyle[] = R"(
QMainWindow, #central { background: palette(window); }
#header { background: palette(window); border-bottom: 2px solid palette(highlight); }
#header QLabel#title { color: palette(highlight); font-weight: bold; padding: 0 10px 0 8px; }
#header QToolButton {
  background: palette(button); color: palette(text); border: none;
  padding: 3px 10px; margin: 4px 0 4px 4px;
}
#header QToolButton:hover { background: palette(light); }
#header QToolButton:disabled { color: palette(mid); }
#header QToolButton:checked { background: palette(highlight); color: #ffffff; font-weight: bold; }
#header QLabel[seg="true"] {
  background: palette(button); color: palette(text); padding: 3px 9px; margin: 4px 4px 4px 0;
}
#header QLabel#down { background: palette(highlight); color: #ffffff; font-weight: bold; }
#statusLine { color: palette(mid); padding: 2px 8px; border-top: 1px solid palette(button); }
QTreeView {
  background: palette(window); alternate-background-color: palette(base);
  border: none; outline: 0; selection-background-color: palette(button);
}
QTreeView::item { padding: 2px 4px; }
QTreeView::item:selected { background: palette(button); }
QHeaderView::section {
  background: palette(window); color: palette(highlight); font-weight: bold;
  border: none; border-bottom: 1px solid palette(button); padding: 3px 6px;
}
QSplitter::handle { background: palette(button); }
QSplitter::handle:hover { background: palette(highlight); }
QToolTip { background: palette(base); color: palette(text); border: 1px solid palette(highlight); }
)";

QLabel *segment(const char *name, QWidget *parent) {
  auto *l = new QLabel(parent);
  l->setObjectName(QLatin1String(name));
  l->setProperty("seg", true);
  return l;
}

QTreeView *table(QWidget *parent) {
  auto *v = new QTreeView(parent);
  v->setRootIsDecorated(false);
  v->setUniformRowHeights(true);
  v->setAlternatingRowColors(true);
  v->setAllColumnsShowFocus(true);
  v->setSelectionBehavior(QAbstractItemView::SelectRows);
  v->setSelectionMode(QAbstractItemView::SingleSelection);
  v->setEditTriggers(QAbstractItemView::NoEditTriggers);
  v->header()->setStretchLastSection(false);
  v->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  return v;
}

// Unpacks a .gz. Run off the main thread: a city database is over a
// hundred megabytes.
bool gunzip(const QString &from, const QString &to) {
  gzFile in = gzopen(QFile::encodeName(from).constData(), "rb");
  if (!in) return false;
  QFile out(to);
  if (!out.open(QIODevice::WriteOnly)) {
    gzclose(in);
    return false;
  }
  char buf[1 << 16];
  int n;
  bool ok = true;
  while ((n = gzread(in, buf, sizeof buf)) > 0) ok = ok && out.write(buf, n) == n;
  ok = ok && n == 0;
  gzclose(in);
  out.close();
  if (!ok) out.remove();
  return ok;
}

}  // namespace

MainWindow::MainWindow(Engine *engine, GeoIp *geo, QWidget *parent)
    : QMainWindow(parent), m_engine(engine), m_geo(geo) {
  setWindowTitle(QStringLiteral("SYN-TRACE"));
  setWindowIcon(QIcon(QStringLiteral(":/syn-trace.svg")));
  setStyleSheet(QLatin1String(kStyle));

  auto *central = new QWidget(this);
  central->setObjectName(QStringLiteral("central"));
  auto *col = new QVBoxLayout(central);
  col->setContentsMargins(0, 0, 0, 0);
  col->setSpacing(0);

  // ---- header ----
  auto *header = new QWidget(central);
  header->setObjectName(QStringLiteral("header"));
  auto *bar = new QHBoxLayout(header);
  bar->setContentsMargins(0, 0, 0, 2);
  bar->setSpacing(0);
  auto *title = new QLabel(QStringLiteral("SYN-TRACE"), header);
  title->setObjectName(QStringLiteral("title"));
  bar->addWidget(title);
  auto button = [&](const QString &text, const QString &tip, bool toggles, std::function<void(bool)> act) {
    auto *b = new QToolButton(header);
    b->setText(text);
    b->setToolTip(tip);
    b->setCheckable(toggles);
    b->setFocusPolicy(Qt::NoFocus);
    connect(b, &QToolButton::clicked, this, act);
    bar->addWidget(b);
    return b;
  };
  QSettings s;
  m_pause = button(tr("PAUSE"), tr("Stop watching: no connections read, no probes sent (Space)"), true, [this](bool on) {
    m_engine->setPaused(on);
    say(on ? tr("Paused.") : QString());
  });
  m_auto = button(tr("AUTO"), tr("Trace the route to every host as it appears.\nOff: only the selected host's."), true,
                  [this](bool on) {
                    m_engine->setAutoTrace(on);
                    QSettings().setValue(QStringLiteral("autoTrace"), on);
                  });
  m_names = button(tr("NAMES"), tr("Ask the system's DNS for the name of each address.\nOff: addresses only, and nothing is asked."),
                   true, [this](bool on) {
                     m_engine->setNames(on);
                     QSettings().setValue(QStringLiteral("names"), on);
                   });
  m_sound = new Sound(this);
  m_soundButton = button(tr("SOUND"),
                         m_sound->available()
                             ? tr("Hear it (M): a blip for a new host, a tick per hop as the selected route is found,\n"
                                  "two notes when it reaches the host, a low one for a lost probe or a host that doesn't answer.")
                             : tr("No sound: none of pw-play, paplay or aplay is installed."),
                         true, [this](bool on) {
                           m_sound->setOn(on);
                           QSettings().setValue(QStringLiteral("sound"), on);
                         });
  m_soundButton->setEnabled(m_sound->available());
  m_soundButton->setChecked(m_sound->available() && s.value(QStringLiteral("sound"), true).toBool());
  m_sound->setOn(m_soundButton->isChecked());
  button(tr("RETRACE"), tr("Trace the selected host's route from nothing (F5)"), false, [this](bool) { m_engine->retrace(); });
  button(tr("WORLD"), tr("Show the whole map (W)"), false, [this](bool) { m_map->fitWorld(); });
  button(tr("ROUTE"), tr("Fit the selected route (F, or double click the map)"), false, [this](bool) { m_map->fitRoute(); });
  m_geoButton = button(tr("GEOIP"), QString(), false, [this](bool) { fetchGeoIp(); });
  m_auto->setChecked(s.value(QStringLiteral("autoTrace"), true).toBool());
  m_names->setChecked(s.value(QStringLiteral("names"), true).toBool());
  m_engine->setAutoTrace(m_auto->isChecked());
  m_engine->setNames(m_names->isChecked());
  bar->addStretch(1);
  m_down = segment("down", header);
  m_up = segment("up", header);
  m_connCount = segment("connCount", header);
  m_hostCount = segment("hostCount", header);
  for (QLabel *l : {m_down, m_up, m_connCount, m_hostCount}) bar->addWidget(l);
  col->addWidget(header);

  const int em = fontMetrics().horizontalAdvance(QLatin1Char('M'));

  // ---- hosts ----
  m_hosts = new HostModel(engine, this);
  m_hostSort = new QSortFilterProxyModel(this);
  m_hostSort->setSourceModel(m_hosts);
  m_hostSort->setSortRole(SortRole);
  m_hostView = table(central);
  m_hostView->setModel(m_hostSort);
  m_hostView->setSortingEnabled(true);
  m_hostView->sortByColumn(HostModel::Total, Qt::DescendingOrder);
  m_hostView->header()->setSectionResizeMode(HostModel::Host, QHeaderView::Stretch);
  const int hw[] = {11, 0, 20, 7, 10, 11, 11, 11};
  for (int i = 0; i < HostModel::ColCount; ++i)
    if (hw[i]) m_hostView->setColumnWidth(i, hw[i] * em);

  // ---- the map, and the selected route's hops ----
  m_map = new MapView(central);
  m_hops = new HopModel(this);
  m_hopView = table(central);
  m_hopView->setModel(m_hops);
  m_hopView->header()->setSectionResizeMode(HopModel::Name, QHeaderView::Stretch);
  const int pw[] = {5, 20, 0, 20, 24, 7, 10, 10, 10};
  for (int i = 0; i < HopModel::ColCount; ++i)
    if (pw[i]) m_hopView->setColumnWidth(i, pw[i] * em);

  m_vsplit = new QSplitter(Qt::Vertical, central);
  m_vsplit->addWidget(m_map);
  m_vsplit->addWidget(m_hopView);
  m_vsplit->setStretchFactor(0, 3);
  m_vsplit->setStretchFactor(1, 1);
  m_vsplit->setChildrenCollapsible(false);

  m_hsplit = new QSplitter(Qt::Horizontal, central);
  m_hsplit->addWidget(m_hostView);
  m_hsplit->addWidget(m_vsplit);
  m_hsplit->setStretchFactor(0, 6);
  m_hsplit->setStretchFactor(1, 7);
  m_hsplit->setChildrenCollapsible(false);
  col->addWidget(m_hsplit, 1);

  m_status = new QLabel(central);
  m_status->setObjectName(QStringLiteral("statusLine"));
  col->addWidget(m_status);
  setCentralWidget(central);

  connect(m_hostView->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
    const auto rows = m_hostView->selectionModel()->selectedRows();
    m_engine->select(rows.isEmpty() ? QString() : m_hosts->ipAt(m_hostSort->mapToSource(rows.first()).row()));
    // Not from here: the selection also changes while the table is in
    // the middle of taking new rows (a re-sort moves the selected one),
    // and the models can't be refreshed from inside their own refresh.
    QMetaObject::invokeMethod(this, &MainWindow::refresh, Qt::QueuedConnection);
  });
  connect(m_hopView->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
          [this](const QModelIndex &cur) { m_map->setHighlightHop(cur.isValid() ? cur.row() + 1 : 0); });
  connect(m_map, &MapView::hostClicked, this, &MainWindow::selectHost);
  connect(m_map, &MapView::hopClicked, this, [this](int ttl) {
    if (ttl >= 1 && ttl <= m_hops->rowCount()) m_hopView->setCurrentIndex(m_hops->index(ttl - 1, 0));
  });
  connect(engine, &Engine::updated, this, &MainWindow::refresh);
  connect(engine, &Engine::event, this, &MainWindow::onEvent);

  new QShortcut(QKeySequence(Qt::Key_Space), this, [this] { m_pause->click(); });
  new QShortcut(QKeySequence(Qt::Key_M), this, [this] { m_soundButton->click(); });
  new QShortcut(QKeySequence(Qt::Key_F5), this, [this] { m_engine->retrace(); });
  new QShortcut(QKeySequence(Qt::Key_W), this, [this] { m_map->fitWorld(); });
  new QShortcut(QKeySequence(Qt::Key_F), this, [this] { m_map->fitRoute(); });
  new QShortcut(QKeySequence(Qt::Key_Escape), this, [this] { m_hostView->clearSelection(); });
  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q), this, [this] { close(); });

  resize(1500, 880);
  m_hsplit->setSizes({700, 800});
  restoreGeometry(s.value(QStringLiteral("geometry")).toByteArray());
  m_vsplit->restoreState(s.value(QStringLiteral("vsplit")).toByteArray());
  m_hsplit->restoreState(s.value(QStringLiteral("hsplit")).toByteArray());

  m_map->setGeoAvailable(m_geo->available());
  refresh();
}

void MainWindow::say(const QString &text) {
  m_said = text;
  refresh();
}

void MainWindow::selectHost(const QString &ip) {
  const int row = m_hosts->rowOf(ip);
  if (row < 0) return;
  const QModelIndex i = m_hostSort->mapFromSource(m_hosts->index(row, 0));
  m_hostView->setCurrentIndex(i);
  m_hostView->scrollTo(i);
}

// The selected route is the one heard in full; the rest of the machine
// is a blip when a host appears and a faint one when its route is found.
void MainWindow::onEvent(Engine::Event what, const QString &ip, int n) {
  const bool selected = ip == m_engine->selected();
  switch (what) {
  case Engine::HostAppeared: m_sound->play(Sound::Appeared); break;
  case Engine::HostLeft: m_sound->play(Sound::Left); break;
  case Engine::HopFound:
    if (selected) m_sound->play(Sound::Hop, n);
    break;
  case Engine::RouteReached: m_sound->play(selected ? Sound::Reached : Sound::ReachedOther); break;
  case Engine::RouteUnreached:
    if (selected) m_sound->play(Sound::Unreached);
    break;
  case Engine::ProbeLost:
    if (selected) m_sound->play(Sound::Lost);
    break;
  }
}

void MainWindow::selectFarthest() {
  const GeoHit home = m_engine->home();
  QString ip;
  double most = -1;
  for (const HostRow &h : m_engine->hosts()) {
    if (h.state != HostRow::Reached || !h.placed() || !home.ok) continue;
    const double km = kmBetween(home.lat, home.lon, h.geo.lat, h.geo.lon);
    if (km > most) {
      most = km;
      ip = h.ip;
    }
  }
  if (!ip.isEmpty()) selectHost(ip);
}

void MainWindow::refresh() {
  if (m_refreshing) return;
  m_refreshing = true;
  m_hosts->refresh();
  m_refreshing = false;
  const HostRow *sel = m_engine->host(m_engine->selected());
  m_hops->setHops(sel ? sel->hops : QList<Hop>());
  m_map->setData(m_engine->hosts(), m_engine->selected(), m_engine->home());
  // Sampled once a second by the engine's tick; a selection change
  // redraws without adding a sample.
  if (sender() == m_engine && !m_engine->paused()) {
    static qint64 last = 0;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (now != last) m_map->addRates(m_engine->downRate(), m_engine->upRate());
    last = now;
  }

  const QString down = fmtRate(m_engine->downRate()), up = fmtRate(m_engine->upRate());
  m_down->setText(QStringLiteral("↓ ") + (down.isEmpty() ? QStringLiteral("0 B/s") : down));
  m_up->setText(QStringLiteral("↑ ") + (up.isEmpty() ? QStringLiteral("0 B/s") : up));
  m_connCount->setText(tr("CONNECTIONS %1").arg(m_engine->connCount()));
  m_hostCount->setText(tr("HOSTS %1").arg(m_engine->hosts().size()));
  if (!m_fetching)
    m_geoButton->setToolTip(m_geo->available()
                                ? tr("Places from %1%2\nPress to fetch this month's DB-IP City Lite and ASN Lite.")
                                      .arg(m_geo->databasePath(), m_geo->hasNetworks() ? QString() : tr("\nNo network (ASN) database."))
                                : tr("No GeoIP database. Press to fetch DB-IP City Lite and ASN Lite (about 70 MB)."));

  // The status line: what was last said, or what the selected host is.
  QString line = m_said;
  if (line.isEmpty() && sel) {
    line = sel->label();
    if (sel->label() != showAddr(sel->ip)) line += QStringLiteral("  ·  ") + showAddr(sel->ip);
    if (sel->geo.ok) line += QStringLiteral("  ·  ") + sel->geo.place();
    if (!sel->net.isEmpty()) line += QStringLiteral("  ·  ") + sel->net;
    line += QStringLiteral("  ·  ") + sel->ports.join(QLatin1Char(' '));
    if (sel->state == HostRow::Reached) line += tr("  ·  %1 hops, answers in %2").arg(sel->hops.size()).arg(fmtMs(sel->rtt()));
    else if (sel->state == HostRow::Unreached) line += tr("  ·  doesn't answer probes; route known for %1 hops").arg(sel->hops.size());
    else line += tr("  ·  tracing…");
    line += sel->udp ? tr("  ·  UDP probes") : tr("  ·  ICMP echo probes");
  }
  if (line.isEmpty())
    line = m_engine->tracing() > 0 ? tr("Tracing %n route(s)…", nullptr, m_engine->tracing())
                                   : tr("Watching this machine's connections. Select a host to follow its route.");
  m_status->setText(line);
}

// DB-IP's Lite databases (CC BY 4.0, db-ip.com), one a month: this
// month's, or last month's in the first days before it is out. The city
// one says where an address is, the ASN one whose network it's on.
void MainWindow::fetchGeoIp() {
  if (m_fetching) return;
  const QString dir = m_geo->dataDir();
  if (QMessageBox::question(this, tr("GeoIP database"),
                            tr("Fetch DB-IP's City Lite and ASN Lite databases from download.db-ip.com?\n\n"
                               "About 70 MB to download, 140 MB on disk, kept in\n%1.\n\n"
                               "IP geolocation by DB-IP (db-ip.com), CC BY 4.0.").arg(dir)) != QMessageBox::Yes)
    return;
  if (!m_net) m_net = new QNetworkAccessManager(this);
  m_fetching = true;
  m_geoButton->setEnabled(false);

  auto finish = [this](const QString &text) {
    m_fetching = false;
    m_geoButton->setEnabled(true);
    m_geo->reload();
    m_map->setGeoAvailable(m_geo->available());
    m_engine->geoChanged();
    say(text);
  };
  auto attempt = std::make_shared<std::function<void(QString, QDate, bool)>>();
  *attempt = [this, attempt, dir, finish](QString kind, QDate month, bool lastTry) {
    const QString name = QStringLiteral("dbip-%1-lite-%2.mmdb").arg(kind, month.toString(QStringLiteral("yyyy-MM")));
    auto *reply = m_net->get(QNetworkRequest(QUrl(QStringLiteral("https://download.db-ip.com/free/%1.gz").arg(name))));
    auto *part = new QFile(dir + QStringLiteral("/geoip.gz.part"), reply);
    part->open(QIODevice::WriteOnly | QIODevice::Truncate);
    connect(reply, &QNetworkReply::readyRead, this, [reply, part] { part->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, kind](qint64 got, qint64 total) {
      say(total > 0 ? tr("GeoIP %1 database: %2 of %3").arg(kind, fmtSize(got), fmtSize(total))
                    : tr("GeoIP %1 database: %2").arg(kind, fmtSize(got)));
    });
    connect(reply, &QNetworkReply::finished, this, [=] {
      part->write(reply->readAll());
      part->close();
      const QString gz = part->fileName();
      const bool ok = reply->error() == QNetworkReply::NoError;
      const QString error = reply->errorString();
      reply->deleteLater();
      if (!ok) {
        QFile::remove(gz);
        if (!lastTry) (*attempt)(kind, month.addMonths(-1), true);
        else finish(tr("GeoIP %1 database not fetched: %2").arg(kind, error));
        return;
      }
      say(tr("GeoIP %1 database: unpacking…").arg(kind));
      const QString target = dir + QLatin1Char('/') + name;
      auto *result = new bool(false);
      QThread *t = QThread::create([=] { *result = gunzip(gz, target + QStringLiteral(".part")); });
      connect(t, &QThread::finished, this, [=] {
        QFile::remove(gz);
        const bool unpacked = *result;
        delete result;
        t->deleteLater();
        if (!unpacked) {
          finish(tr("GeoIP %1 database: could not unpack it.").arg(kind));
          return;
        }
        // The old ones of its kind go: the newest is the one that's read.
        const auto old = QDir(dir).entryInfoList({QStringLiteral("dbip-%1-lite-*.mmdb").arg(kind)}, QDir::Files);
        for (const QFileInfo &fi : old) QFile::remove(fi.absoluteFilePath());
        QFile::rename(target + QStringLiteral(".part"), target);
        if (kind == QLatin1String("city")) (*attempt)(QStringLiteral("asn"), QDate::currentDate(), false);
        else finish(tr("GeoIP databases fetched into %1.").arg(dir));
      });
      t->start();
    });
  };
  (*attempt)(QStringLiteral("city"), QDate::currentDate(), false);
}

void MainWindow::closeEvent(QCloseEvent *e) {
  QSettings s;
  s.setValue(QStringLiteral("geometry"), saveGeometry());
  s.setValue(QStringLiteral("vsplit"), m_vsplit->saveState());
  s.setValue(QStringLiteral("hsplit"), m_hsplit->saveState());
  e->accept();
}

void MainWindow::changeEvent(QEvent *e) {
  // A theme switch reaches the window as qt6ct's new palette.
  if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) {
    Syn::reload();
    update();
  }
  QMainWindow::changeEvent(e);
}
