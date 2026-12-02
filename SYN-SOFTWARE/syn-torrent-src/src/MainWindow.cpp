#include "MainWindow.h"

#include "GeoIp.h"
#include "MapView.h"
#include "Models.h"
#include "PieceBar.h"
#include "Syn.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDate>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <zlib.h>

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
#header QToolButton#add { background: palette(highlight); color: #ffffff; font-weight: bold; }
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
QTreeView::item:selected { background: palette(button); color: palette(text); }
QHeaderView::section {
  background: palette(window); color: palette(highlight); font-weight: bold;
  border: none; border-bottom: 1px solid palette(button); padding: 3px 6px;
}
QSplitter::handle { background: palette(button); }
QSplitter::handle:hover { background: palette(highlight); }
QToolTip { background: palette(base); color: palette(text); border: 1px solid palette(highlight); }
QDialog { background: palette(window); }
QLineEdit {
  background: palette(base); color: palette(text); border: 1px solid palette(highlight);
  padding: 3px 6px; selection-background-color: palette(highlight); selection-color: #ffffff;
}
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

MainWindow::MainWindow(Engine *engine, GeoIp *geo, const QString &dataDir, QWidget *parent)
    : QMainWindow(parent), m_engine(engine), m_geo(geo), m_dataDir(dataDir) {
  setWindowTitle(QStringLiteral("SYN-TORRENT"));
  setWindowIcon(QIcon(QStringLiteral(":/syn-torrent.svg")));
  setAcceptDrops(true);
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
  auto *title = new QLabel(QStringLiteral("SYN-TORRENT"), header);
  title->setObjectName(QStringLiteral("title"));
  bar->addWidget(title);
  auto button = [&](const QString &text, const QString &tip, void (MainWindow::*slot)()) {
    auto *b = new QToolButton(header);
    b->setText(text);
    b->setToolTip(tip);
    b->setFocusPolicy(Qt::NoFocus);
    connect(b, &QToolButton::clicked, this, slot);
    bar->addWidget(b);
    return b;
  };
  auto *add = button(tr("+ MAGNET"), tr("Add a magnet link or a .torrent file (Ctrl+N; Ctrl+V adds what's copied)"),
                     static_cast<void (MainWindow::*)()>(nullptr));
  add->setObjectName(QStringLiteral("add"));
  disconnect(add, nullptr, this, nullptr);
  connect(add, &QToolButton::clicked, this, [this] { showAddDialog(QString()); });
  button(tr("PAUSE"), tr("Pause the selected torrents (Space)"), &MainWindow::pauseSelected);
  button(tr("RESUME"), tr("Resume the selected torrents (Space)"), &MainWindow::resumeSelected);
  button(tr("REMOVE"), tr("Remove the selected torrents (Delete)"), &MainWindow::removeSelected);
  button(tr("FOLDER"), tr("Open where the selected torrent saves (Ctrl+O)"), &MainWindow::openFolder);
  m_geoButton = button(tr("GEOIP"), QString(), &MainWindow::fetchGeoIp);
  bar->addStretch(1);
  m_down = segment("down", header);
  m_up = segment("up", header);
  m_peerCount = segment("peerCount", header);
  m_dht = segment("dht", header);
  for (QLabel *l : {m_down, m_up, m_peerCount, m_dht}) bar->addWidget(l);
  col->addWidget(header);

  // ---- torrents ----
  m_torrents = new TorrentModel(engine, this);
  m_torrentView = table(central);
  m_torrentView->setModel(m_torrents);
  m_torrentView->setSelectionMode(QAbstractItemView::ExtendedSelection);
  m_torrentView->setItemDelegateForColumn(TorrentModel::Progress, new BarDelegate(this));
  auto *th = m_torrentView->header();
  th->setSectionResizeMode(TorrentModel::Name, QHeaderView::Stretch);
  const int em = fontMetrics().horizontalAdvance(QLatin1Char('M'));
  const int widths[] = {0, 26, 11, 13, 13, 15, 11, 14};
  for (int i = 1; i < TorrentModel::ColCount; ++i) m_torrentView->setColumnWidth(i, widths[i] * em);

  // ---- the selected torrent: piece bar, map, peers ----
  auto *lower = new QWidget(central);
  auto *lowerCol = new QVBoxLayout(lower);
  lowerCol->setContentsMargins(0, 0, 0, 0);
  lowerCol->setSpacing(0);
  m_pieceBar = new PieceBar(lower);
  lowerCol->addWidget(m_pieceBar);

  m_map = new MapView(lower);
  m_peers = new PeerModel(this);
  m_peerSort = new QSortFilterProxyModel(this);
  m_peerSort->setSourceModel(m_peers);
  m_peerSort->setSortRole(SortRole);
  m_peerView = table(lower);
  m_peerView->setModel(m_peerSort);
  m_peerView->setSortingEnabled(true);
  m_peerView->sortByColumn(PeerModel::Down, Qt::DescendingOrder);
  m_peerView->setItemDelegateForColumn(PeerModel::Progress, new BarDelegate(this));
  const int pw[] = {6, 24, 24, 22, 7, 9, 12, 12, 11, 11};
  for (int i = 0; i < PeerModel::ColCount; ++i) m_peerView->setColumnWidth(i, pw[i] * em);

  m_hsplit = new QSplitter(Qt::Horizontal, lower);
  m_hsplit->addWidget(m_map);
  m_hsplit->addWidget(m_peerView);
  m_hsplit->setStretchFactor(0, 5);
  m_hsplit->setStretchFactor(1, 3);
  m_hsplit->setChildrenCollapsible(false);
  lowerCol->addWidget(m_hsplit, 1);

  m_vsplit = new QSplitter(Qt::Vertical, central);
  m_vsplit->addWidget(m_torrentView);
  m_vsplit->addWidget(lower);
  m_vsplit->setStretchFactor(0, 1);
  m_vsplit->setStretchFactor(1, 3);
  m_vsplit->setChildrenCollapsible(false);
  col->addWidget(m_vsplit, 1);

  m_status = new QLabel(central);
  m_status->setObjectName(QStringLiteral("statusLine"));
  col->addWidget(m_status);
  setCentralWidget(central);

  connect(m_torrentView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
          &MainWindow::selectionChanged);
  connect(m_torrentView, &QTreeView::doubleClicked, this, &MainWindow::openFolder);
  connect(m_peerView->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
          [this](const QModelIndex &cur) {
            const PeerRow *p = m_peers->peerAt(m_peerSort->mapToSource(cur).row());
            m_map->setHighlight(p && p->geo.ok ? p->geo.key() : QString());
          });
  connect(engine, &Engine::updated, this, &MainWindow::refresh);
  connect(engine, &Engine::listChanged, this, &MainWindow::relist);
  connect(engine, &Engine::message, this, &MainWindow::say);

  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_N), this, [this] { showAddDialog(QString()); });
  new QShortcut(QKeySequence::Paste, this, [this] { paste(); });
  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_O), this, [this] { openFolder(); });
  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q), this, [this] { close(); });
  new QShortcut(QKeySequence::Delete, m_torrentView, [this] { removeSelected(); }, Qt::WidgetShortcut);
  new QShortcut(QKeySequence(Qt::Key_Space), m_torrentView, [this] {
    // Space: pause what runs, resume what's paused.
    bool anyRunning = false;
    for (const QString &id : selectedIds())
      if (const TorrentRow *r = m_engine->torrent(id)) anyRunning = anyRunning || !r->paused();
    anyRunning ? pauseSelected() : resumeSelected();
  }, Qt::WidgetShortcut);

  QSettings s;
  resize(1280, 800);
  restoreGeometry(s.value(QStringLiteral("geometry")).toByteArray());
  m_vsplit->restoreState(s.value(QStringLiteral("vsplit")).toByteArray());
  m_hsplit->restoreState(s.value(QStringLiteral("hsplit")).toByteArray());

  m_map->setGeoAvailable(m_geo->available());
  say(tr("Listening on port %1. Saving to %2.").arg(m_engine->listenPort()).arg(savePath()));
  refresh();
}

void MainWindow::say(const QString &text) { m_status->setText(text); }

QString MainWindow::savePath() const {
  QString def = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  if (def.isEmpty()) def = QDir::homePath();
  return QSettings().value(QStringLiteral("savePath"), def).toString();
}

void MainWindow::setSavePath(const QString &dir) { QSettings().setValue(QStringLiteral("savePath"), dir); }

QStringList MainWindow::selectedIds() const {
  QStringList ids;
  const auto rows = m_torrentView->selectionModel()->selectedRows();
  for (const QModelIndex &i : rows) ids << m_torrents->idAt(i.row());
  return ids;
}

void MainWindow::selectionChanged() {
  const QStringList ids = selectedIds();
  m_selected = ids.size() == 1 ? ids.first() : QString();
  refresh();
}

void MainWindow::relist() {
  // The model starts over; the selection is put back by info-hash.
  const QStringList ids = selectedIds();
  m_torrents->relist();
  auto *sel = m_torrentView->selectionModel();
  for (const QString &id : ids) {
    const int row = m_torrents->rowOf(id);
    if (row >= 0) sel->select(m_torrents->index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
  }
  // Nothing selected and something to select: the newest.
  if (sel->selectedRows().isEmpty() && m_torrents->rowCount() > 0)
    m_torrentView->setCurrentIndex(m_torrents->index(m_torrents->rowCount() - 1, 0));
  selectionChanged();
}

void MainWindow::refresh() {
  m_torrents->refresh();
  if (!m_selected.isEmpty() && !m_engine->torrent(m_selected)) m_selected.clear();

  // One torrent selected: its bar, its peers. Otherwise every peer.
  m_pieceBar->setTorrent(m_selected.isEmpty() ? nullptr : m_engine->torrent(m_selected));
  const QList<PeerRow> peers = m_engine->peers(m_selected);
  m_peers->setPeers(peers);
  m_map->setPeers(peers);
  if (m_engine->externalIp() != m_homeIp || !m_geo->available()) {
    m_homeIp = m_engine->externalIp();
    m_map->setHome(m_homeIp.isEmpty() ? GeoHit() : m_geo->lookup(m_homeIp));
  }
  // Sampled once a second by the engine's tick; a selection change
  // redraws without adding a sample.
  if (sender() == m_engine) m_map->addRates(m_engine->downRate(), m_engine->upRate());

  int total = 0;
  for (const TorrentRow &r : m_engine->torrents()) total += r.peers;
  const QString down = fmtRate(m_engine->downRate()), up = fmtRate(m_engine->upRate());
  m_down->setText(QStringLiteral("↓ ") + (down.isEmpty() ? QStringLiteral("0 B/s") : down));
  m_up->setText(QStringLiteral("↑ ") + (up.isEmpty() ? QStringLiteral("0 B/s") : up));
  m_peerCount->setText(tr("PEERS %1").arg(total));
  m_dht->setText(tr("DHT %1").arg(m_engine->dhtNodes()));
  if (!m_fetching)
    m_geoButton->setToolTip(m_geo->available()
                                ? tr("GeoIP database: %1\nPress to fetch this month's DB-IP City Lite.").arg(m_geo->databasePath())
                                : tr("No GeoIP database. Press to fetch DB-IP City Lite (about 60 MB)."));
}

void MainWindow::addLink(const QString &link, bool ask) {
  if (ask) {
    showAddDialog(link);
    return;
  }
  QString why;
  if (!m_engine->add(link, savePath(), &why)) say(tr("Not added: %1").arg(why));
  else say(tr("Added. Saving to %1.").arg(savePath()));
}

void MainWindow::showAddDialog(const QString &prefill) {
  QDialog d(this);
  d.setWindowTitle(tr("Add a torrent"));
  auto *form = new QFormLayout(&d);
  auto *link = new QLineEdit(&d);
  link->setMinimumWidth(fontMetrics().horizontalAdvance(QLatin1Char('M')) * 70);
  link->setPlaceholderText(tr("magnet:?xt=urn:btih:…  or the path of a .torrent file"));
  QString text = prefill;
  if (text.isEmpty()) {
    const QString clip = QApplication::clipboard()->text().trimmed();
    if (clip.startsWith(QLatin1String("magnet:"), Qt::CaseInsensitive)) text = clip;
  }
  link->setText(text);
  auto *linkRow = new QHBoxLayout;
  linkRow->addWidget(link, 1);
  auto *file = new QPushButton(tr("File…"), &d);
  linkRow->addWidget(file);
  form->addRow(tr("Link"), linkRow);

  auto *dir = new QLineEdit(savePath(), &d);
  auto *dirRow = new QHBoxLayout;
  dirRow->addWidget(dir, 1);
  auto *browse = new QPushButton(tr("Folder…"), &d);
  dirRow->addWidget(browse);
  form->addRow(tr("Save to"), dirRow);

  auto *why = new QLabel(&d);
  form->addRow(why);
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
  buttons->button(QDialogButtonBox::Ok)->setText(tr("Add"));
  form->addRow(buttons);

  connect(file, &QPushButton::clicked, &d, [&] {
    const QString f = QFileDialog::getOpenFileName(&d, tr("A .torrent file"), QDir::homePath(), tr("Torrents (*.torrent)"));
    if (!f.isEmpty()) link->setText(f);
  });
  connect(browse, &QPushButton::clicked, &d, [&] {
    const QString f = QFileDialog::getExistingDirectory(&d, tr("Save to"), dir->text());
    if (!f.isEmpty()) dir->setText(f);
  });
  connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  connect(buttons, &QDialogButtonBox::accepted, &d, [&] {
    QString reason;
    if (dir->text().trimmed().isEmpty()) reason = tr("Nowhere to save to.");
    else if (m_engine->add(link->text(), dir->text().trimmed(), &reason)) {
      setSavePath(dir->text().trimmed());
      say(tr("Added. Saving to %1.").arg(dir->text().trimmed()));
      d.accept();
      return;
    }
    why->setText(reason);
  });
  d.exec();
}

void MainWindow::paste() {
  const QString clip = QApplication::clipboard()->text().trimmed();
  if (clip.startsWith(QLatin1String("magnet:"), Qt::CaseInsensitive)) addLink(clip, false);
  else say(tr("What's copied isn't a magnet link."));
}

void MainWindow::pauseSelected() {
  for (const QString &id : selectedIds()) m_engine->pause(id);
}

void MainWindow::resumeSelected() {
  for (const QString &id : selectedIds()) m_engine->resume(id);
}

void MainWindow::removeSelected() {
  const QStringList ids = selectedIds();
  if (ids.isEmpty()) return;
  QMessageBox box(this);
  box.setWindowTitle(tr("Remove"));
  const TorrentRow *first = m_engine->torrent(ids.first());
  box.setText(ids.size() == 1 && first ? tr("Remove %1?").arg(first->name) : tr("Remove %1 torrents?").arg(ids.size()));
  box.setInformativeText(tr("Removing from the list keeps what was downloaded. Deleting the files can't be undone."));
  auto *keep = box.addButton(tr("Remove from the list"), QMessageBox::AcceptRole);
  auto *wipe = box.addButton(tr("Remove and delete the files"), QMessageBox::DestructiveRole);
  box.addButton(QMessageBox::Cancel);
  box.setDefaultButton(keep);
  box.exec();
  if (box.clickedButton() != keep && box.clickedButton() != wipe) return;
  for (const QString &id : ids) m_engine->remove(id, box.clickedButton() == wipe);
}

void MainWindow::openFolder() {
  const QStringList ids = selectedIds();
  if (ids.isEmpty()) return;
  if (const TorrentRow *r = m_engine->torrent(ids.first()))
    QDesktopServices::openUrl(QUrl::fromLocalFile(r->savePath));
}

// DB-IP's City Lite database (CC BY 4.0, db-ip.com), one a month:
// this month's, or last month's in the first days before it is out.
void MainWindow::fetchGeoIp() {
  if (m_fetching) return;
  if (QMessageBox::question(this, tr("GeoIP database"),
                            tr("Fetch DB-IP's City Lite database from download.db-ip.com?\n\n"
                               "About 60 MB to download, 130 MB on disk, kept in\n%1.\n\n"
                               "IP geolocation by DB-IP (db-ip.com), CC BY 4.0.").arg(m_dataDir)) != QMessageBox::Yes)
    return;
  if (!m_net) m_net = new QNetworkAccessManager(this);
  m_fetching = true;
  m_geoButton->setEnabled(false);

  auto attempt = std::make_shared<std::function<void(QDate, bool)>>();
  *attempt = [this, attempt](QDate month, bool lastTry) {
    const QString name = QStringLiteral("dbip-city-lite-%1.mmdb").arg(month.toString(QStringLiteral("yyyy-MM")));
    auto *reply = m_net->get(QNetworkRequest(QUrl(QStringLiteral("https://download.db-ip.com/free/%1.gz").arg(name))));
    auto *part = new QFile(m_dataDir + QStringLiteral("/geoip.gz.part"), reply);
    part->open(QIODevice::WriteOnly | QIODevice::Truncate);
    connect(reply, &QNetworkReply::readyRead, this, [reply, part] { part->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
      say(total > 0 ? tr("GeoIP database: %1 of %2").arg(fmtSize(got), fmtSize(total)) : tr("GeoIP database: %1").arg(fmtSize(got)));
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
        if (!lastTry) {
          (*attempt)(month.addMonths(-1), true);
          return;
        }
        m_fetching = false;
        m_geoButton->setEnabled(true);
        say(tr("GeoIP database not fetched: %1").arg(error));
        return;
      }
      say(tr("GeoIP database: unpacking…"));
      const QString target = m_dataDir + QLatin1Char('/') + name;
      auto *result = new bool(false);
      QThread *t = QThread::create([=] { *result = gunzip(gz, target + QStringLiteral(".part")); });
      connect(t, &QThread::finished, this, [=] {
        QFile::remove(gz);
        if (*result) {
          // The old ones go: the newest is the one that's read.
          const auto old = QDir(m_dataDir).entryInfoList({QStringLiteral("*.mmdb")}, QDir::Files);
          for (const QFileInfo &fi : old) QFile::remove(fi.absoluteFilePath());
          QFile::rename(target + QStringLiteral(".part"), target);
          m_geo->reload();
          m_map->setGeoAvailable(m_geo->available());
          m_homeIp.clear();
          say(tr("GeoIP database: %1").arg(m_geo->databasePath()));
        } else {
          say(tr("GeoIP database: could not unpack it."));
        }
        delete result;
        m_fetching = false;
        m_geoButton->setEnabled(true);
        t->deleteLater();
      });
      t->start();
    });
  };
  (*attempt)(QDate::currentDate(), false);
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

void MainWindow::dragEnterEvent(QDragEnterEvent *e) {
  if (e->mimeData()->hasUrls() || e->mimeData()->hasText()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e) {
  const QMimeData *m = e->mimeData();
  if (m->hasUrls()) {
    for (const QUrl &u : m->urls()) addLink(u.isLocalFile() ? u.toLocalFile() : u.toString(), false);
  } else if (m->hasText()) {
    addLink(m->text().trimmed(), false);
  }
  e->acceptProposedAction();
}
