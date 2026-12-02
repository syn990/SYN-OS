#include "Models.h"

#include "Syn.h"

#include <QColor>
#include <QGuiApplication>
#include <QPalette>

namespace {
QString whereOf(const GeoHit &geo, bool doubt, bool local) {
  if (local) return QObject::tr("local");
  if (!geo.ok) return QString();
  return geo.cc + QStringLiteral("  ") + (geo.city.isEmpty() ? geo.country : geo.city) + (doubt ? QStringLiteral(" ?") : QString());
}

const char kDoubt[] = QT_TRANSLATE_NOOP("QObject",
    "The database's place for this address is further away than its answers could have come from in the time they "
    "took, so it isn't drawn there.");
}  // namespace

// ---- hosts ----

HostModel::HostModel(Engine *engine, QObject *parent) : QAbstractTableModel(parent), m_engine(engine) {}

int HostModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }
int HostModel::columnCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : ColCount; }

QString HostModel::ipAt(int row) const { return row >= 0 && row < m_rows.size() ? m_rows[row].ip : QString(); }

int HostModel::rowOf(const QString &ip) const {
  for (int i = 0; i < m_rows.size(); ++i)
    if (m_rows[i].ip == ip) return i;
  return -1;
}

void HostModel::refresh() {
  // The engine only ever takes hosts out and adds them at the end.
  const QList<HostRow> &now = m_engine->hosts();
  for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
    if (m_engine->host(m_rows[i].ip)) continue;
    beginRemoveRows(QModelIndex(), i, i);
    m_rows.removeAt(i);
    endRemoveRows();
  }
  if (now.size() > m_rows.size()) {
    beginInsertRows(QModelIndex(), int(m_rows.size()), int(now.size()) - 1);
    m_rows.append(now.mid(m_rows.size()));
    endInsertRows();
  }
  m_rows = now;
  if (!m_rows.isEmpty()) emit dataChanged(index(0, 0), index(int(m_rows.size()) - 1, ColCount - 1));
}

QVariant HostModel::headerData(int section, Qt::Orientation o, int role) const {
  if (o != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
  static const char *const names[] = {"PROGRAM", "HOST", "WHERE", "HOPS", "TIME", "↓", "↑", "TOTAL"};
  return section >= 0 && section < ColCount ? QString::fromUtf8(names[section]) : QVariant();
}

QVariant HostModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() >= m_rows.size()) return QVariant();
  const HostRow &h = m_rows[index.row()];
  const int col = index.column();

  if (role == Qt::DisplayRole) {
    switch (col) {
    case Proc: return h.procs.join(QStringLiteral(", "));
    case Host: return h.label();
    case Where: return whereOf(h.geo, h.doubt, h.local);
    case Hops:
      switch (h.state) {
      case HostRow::Waiting: return QStringLiteral("…");
      case HostRow::Off: return QString();
      case HostRow::Tracing: return h.hops.isEmpty() ? QStringLiteral("…") : QStringLiteral("%1…").arg(h.hops.size());
      case HostRow::Reached: return QString::number(h.hops.size());
      case HostRow::Unreached: return QStringLiteral("%1+").arg(h.hops.size());
      }
      return QVariant();
    case Rtt: return fmtMs(h.rtt());
    case Down: return fmtRate(h.rateIn);
    case Up: return fmtRate(h.rateOut);
    case Total: return h.total > 0 ? fmtSize(h.total) : QString();
    }
  }
  if (role == SortRole) {
    switch (col) {
    case Proc: return h.procs.join(QLatin1Char(' ')).toLower();
    case Host: return h.label().toLower();
    case Where: return whereOf(h.geo, false, h.local);
    case Hops: return int(h.hops.size());
    case Rtt: return h.rtt() < 0 ? 1e9 : h.rtt();
    case Down: return h.rateIn;
    case Up: return h.rateOut;
    case Total: return h.total;
    }
  }
  if (role == Qt::TextAlignmentRole && col >= Hops) return int(Qt::AlignRight | Qt::AlignVCenter);
  // A host whose connections have all closed is on its way off the list.
  if (role == Qt::ForegroundRole && !h.live) return QGuiApplication::palette().color(QPalette::Mid);
  if (role == Qt::ToolTipRole) {
    QStringList lines;
    if (!h.name.isEmpty()) lines << h.name;
    lines << h.ip;
    if (h.geo.ok) lines << h.geo.place();
    if (h.doubt) lines << QObject::tr(kDoubt);
    if (!h.net.isEmpty()) lines << h.net;
    lines << QObject::tr("%n connection(s)", nullptr, h.conns) + QStringLiteral("  ") + h.ports.join(QLatin1Char(' '));
    if (!h.procs.isEmpty()) lines << h.procs.join(QStringLiteral(", "));
    if (h.state == HostRow::Unreached)
      lines << QObject::tr("It doesn't answer probes: the route is known as far as hop %1.").arg(h.hops.size());
    return lines.join(QLatin1Char('\n'));
  }
  return QVariant();
}

// ---- hops ----

HopModel::HopModel(QObject *parent) : QAbstractTableModel(parent) {}

int HopModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_hops.size()); }
int HopModel::columnCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : ColCount; }

void HopModel::setHops(const QList<Hop> &hops) {
  if (hops.size() != m_hops.size()) {
    beginResetModel();
    m_hops = hops;
    endResetModel();
    return;
  }
  m_hops = hops;
  if (!m_hops.isEmpty()) emit dataChanged(index(0, 0), index(int(m_hops.size()) - 1, ColCount - 1));
}

QVariant HopModel::headerData(int section, Qt::Orientation o, int role) const {
  if (o != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
  static const char *const names[] = {"#", "ADDRESS", "NAME", "WHERE", "NETWORK", "LOST", "LAST", "AVERAGE", "BEST"};
  return section >= 0 && section < ColCount ? QString::fromUtf8(names[section]) : QVariant();
}

QVariant HopModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() >= m_hops.size()) return QVariant();
  const Hop &hop = m_hops[index.row()];
  const int col = index.column();
  const bool silent = hop.ip.isEmpty();

  if (role == Qt::DisplayRole) {
    switch (col) {
    case Ttl: return hop.ttl;
    case Ip: return silent ? QStringLiteral("*") : showAddr(hop.ip);
    case Name: return silent ? QObject::tr("no answer") : (hop.unreachable ? QObject::tr("%1 (can't deliver)").arg(showName(hop.name)).trimmed() : showName(hop.name));
    case Where: return silent ? QString() : whereOf(hop.geo, hop.doubt, hop.local);
    case Net: return hop.net;
    case Loss: return hop.sent ? QStringLiteral("%1%").arg(hop.loss()) : QString();
    case Last: return fmtMs(hop.last);
    case Avg: return fmtMs(hop.avg());
    case Best: return fmtMs(hop.best);
    }
  }
  if (role == Qt::TextAlignmentRole && (col == Ttl || col >= Loss)) return int(Qt::AlignRight | Qt::AlignVCenter);
  if (role == Qt::ForegroundRole) {
    if (silent) return QGuiApplication::palette().color(QPalette::Mid);
    if (col == Loss && hop.loss() > 0) return Syn::from(QGuiApplication::palette()).urgent;
    if (hop.dest && col <= Name) return QGuiApplication::palette().color(QPalette::Highlight);
  }
  if (role == Qt::ToolTipRole && !silent) {
    QStringList lines;
    lines << QStringLiteral("#%1  %2").arg(hop.ttl).arg(hop.ip);
    if (!hop.name.isEmpty()) lines << hop.name;
    if (hop.geo.ok) lines << hop.geo.place();
    if (hop.doubt) lines << QObject::tr(kDoubt);
    if (!hop.net.isEmpty()) lines << hop.net;
    lines << QObject::tr("%1 of %2 answered  ·  best %3  ·  worst %4")
                 .arg(hop.recv).arg(hop.sent).arg(fmtMs(hop.best), fmtMs(hop.worst));
    return lines.join(QLatin1Char('\n'));
  }
  return QVariant();
}
