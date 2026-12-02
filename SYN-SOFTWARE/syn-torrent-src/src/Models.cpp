#include "Models.h"

#include "Syn.h"

#include <QPainter>

// ---- torrents ----

TorrentModel::TorrentModel(Engine *engine, QObject *parent) : QAbstractTableModel(parent), m_engine(engine) {}

int TorrentModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : int(m_engine->torrents().size());
}

int TorrentModel::columnCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : ColCount; }

QString TorrentModel::idAt(int row) const {
  const auto &rows = m_engine->torrents();
  return row >= 0 && row < rows.size() ? rows[row].id : QString();
}

int TorrentModel::rowOf(const QString &id) const {
  const auto &rows = m_engine->torrents();
  for (int i = 0; i < rows.size(); ++i)
    if (rows[i].id == id) return i;
  return -1;
}

void TorrentModel::refresh() {
  if (rowCount() > 0) emit dataChanged(index(0, 0), index(rowCount() - 1, ColCount - 1));
}

void TorrentModel::relist() {
  beginResetModel();
  endResetModel();
}

static BarLook lookOf(const TorrentRow &r) {
  switch (r.state) {
    case TorrentRow::Error: return BarError;
    case TorrentRow::Paused:
    case TorrentRow::Queued: return BarIdle;
    case TorrentRow::Finished:
    case TorrentRow::Seeding: return BarDone;
    default: return BarActive;
  }
}

QVariant TorrentModel::data(const QModelIndex &index, int role) const {
  const auto &rows = m_engine->torrents();
  if (!index.isValid() || index.row() >= rows.size()) return QVariant();
  const TorrentRow &r = rows[index.row()];
  if (role == Qt::DisplayRole) {
    switch (index.column()) {
      case Name: return r.name;
      case Progress: return QStringLiteral("%1%").arg(r.progress * 100.0, 0, 'f', 1);
      case Size: return r.size > 0 ? fmtSize(r.size) : QString();
      case Down: return fmtRate(r.down);
      case Up: return fmtRate(r.up);
      case Peers: return QStringLiteral("%1 (%2)").arg(r.peers).arg(r.seeds);
      case Eta: return fmtEta(r.eta);
      case Status: return r.stateText();
    }
  } else if (role == Qt::ToolTipRole) {
    if (!r.error.isEmpty()) return r.error;
    return QStringLiteral("%1\n%2\n%3").arg(r.name, r.savePath, r.id);
  } else if (role == Qt::TextAlignmentRole) {
    return int(index.column() == Name ? Qt::AlignLeft | Qt::AlignVCenter
               : index.column() == Status ? Qt::AlignCenter
                                          : Qt::AlignRight | Qt::AlignVCenter);
  } else if (role == BarFraction) {
    return r.progress;
  } else if (role == BarKind) {
    return int(lookOf(r));
  }
  return QVariant();
}

QVariant TorrentModel::headerData(int section, Qt::Orientation o, int role) const {
  if (o != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
  static const char *const names[] = {"NAME", "PROGRESS", "SIZE", "DOWN", "UP", "PEERS (SEEDS)", "ETA", "STATUS"};
  return QLatin1String(names[section]);
}

// ---- peers ----

// A peer's address as the table shows it. Test builds can hide most of
// it ($SYN_TORRENT_MASK): pictures of the window get published, and the
// peers in them are real people.
static QString shownAddress(const PeerRow &p) {
#ifdef SYN_TORRENT_TEST
  if (qEnvironmentVariableIsSet("SYN_TORRENT_MASK")) {
    const QChar sep = p.ip.contains(QLatin1Char(':')) ? QLatin1Char(':') : QLatin1Char('.');
    return p.ip.section(sep, 0, 1) + (sep == QLatin1Char(':') ? QStringLiteral(":xxxx:xxxx::x") : QStringLiteral(".xxx.xxx"));
  }
#endif
  return QStringLiteral("%1:%2").arg(p.ip).arg(p.port);
}

PeerModel::PeerModel(QObject *parent) : QAbstractTableModel(parent) {}

int PeerModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_peers.size()); }
int PeerModel::columnCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : ColCount; }

const PeerRow *PeerModel::peerAt(int row) const {
  return row >= 0 && row < m_peers.size() ? &m_peers[row] : nullptr;
}

void PeerModel::setPeers(const QList<PeerRow> &peers) {
  // The same peers with new numbers is the usual case: the rows stay
  // (and the selection with them) when the addresses haven't changed.
  bool same = peers.size() == m_peers.size();
  for (int i = 0; same && i < peers.size(); ++i)
    same = peers[i].ip == m_peers[i].ip && peers[i].port == m_peers[i].port &&
           peers[i].torrentId == m_peers[i].torrentId;
  if (same) {
    m_peers = peers;
    if (!m_peers.isEmpty()) emit dataChanged(index(0, 0), index(rowCount() - 1, ColCount - 1));
  } else {
    beginResetModel();
    m_peers = peers;
    endResetModel();
  }
}

QVariant PeerModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() >= m_peers.size()) return QVariant();
  const PeerRow &p = m_peers[index.row()];
  if (role == Qt::DisplayRole) {
    switch (index.column()) {
      case Cc: return p.geo.ok ? p.geo.cc : QStringLiteral("--");
      case Place: return p.geo.ok ? p.geo.place() : QString();
      case Ip: return shownAddress(p);
      case Client: return p.client;
      case Flags: return p.flags;
      case Progress: return QStringLiteral("%1%").arg(p.progress * 100.0, 0, 'f', 0);
      case Down: return fmtRate(p.down);
      case Up: return fmtRate(p.up);
      case Got: return p.totalDown > 0 ? fmtSize(p.totalDown) : QString();
      case Sent: return p.totalUp > 0 ? fmtSize(p.totalUp) : QString();
    }
  } else if (role == SortRole) {
    switch (index.column()) {
      case Cc: return p.geo.cc;
      case Place: return p.geo.country + p.geo.city;
      case Ip: return p.ip;
      case Client: return p.client;
      case Flags: return p.flags;
      case Progress: return p.progress;
      case Down: return p.down;
      case Up: return p.up;
      case Got: return p.totalDown;
      case Sent: return p.totalUp;
    }
  } else if (role == Qt::TextAlignmentRole) {
    return int(index.column() <= Flags ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignRight | Qt::AlignVCenter);
  } else if (role == BarFraction) {
    return p.progress;
  } else if (role == BarKind) {
    return int(p.progress >= 1.0 ? BarDone : BarActive);
  } else if (role == Qt::ToolTipRole && index.column() == Flags) {
    return tr("D/d downloading from it / want to, choked\nU/u uploading to it / it wants, choked\n"
              "S seed   I it connected to us   E encrypted   P uTP   X snubbed");
  }
  return QVariant();
}

QVariant PeerModel::headerData(int section, Qt::Orientation o, int role) const {
  if (o != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
  static const char *const names[] = {"CC", "WHERE", "ADDRESS", "CLIENT", "FLAGS", "HAS", "DOWN", "UP", "GOT", "SENT"};
  return QLatin1String(names[section]);
}

// ---- the bar ----

void BarDelegate::drawBar(QPainter *p, const QRect &r, double fraction, BarLook look, const QPalette &pal,
                          const QString &label) {
  const Syn c = Syn::from(pal);
  const QColor fill = look == BarError ? c.urgent : look == BarIdle ? c.border : c.accent;
  p->save();
  p->setRenderHint(QPainter::Antialiasing, false);
  p->fillRect(r, c.bgAlt);
  p->setPen(look == BarError ? c.urgent : c.border);
  p->drawRect(r.adjusted(0, 0, -1, -1));

  // Blocks, a gap between each; the last one is as wide as what's left.
  const QRect in = r.adjusted(2, 2, -2, -2);
  const int block = qMax(4, in.height() / 2), gap = 1;
  const int filled = int(in.width() * qBound(0.0, fraction, 1.0) + 0.5);
  for (int x = 0; x < filled; x += block + gap)
    p->fillRect(in.left() + x, in.top(), qMin(block, filled - x), in.height(), fill);

  if (!label.isEmpty()) {
    // The text twice, clipped: in the theme's text colour off the bar,
    // in the background's on it, so it reads at every percentage.
    const QRect onBar(in.left(), in.top(), filled, in.height());
    p->setPen(c.text);
    p->drawText(r, Qt::AlignCenter, label);
    p->setClipRect(onBar);
    p->setPen(look == BarIdle ? c.text : c.bg);
    p->drawText(r, Qt::AlignCenter, label);
  }
  p->restore();
}

void BarDelegate::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const {
  QStyleOptionViewItem o = opt;
  initStyleOption(&o, index);
  const QString label = o.text;
  o.text.clear();
  o.widget->style()->drawControl(QStyle::CE_ItemViewItem, &o, p, o.widget);
  drawBar(p, opt.rect.adjusted(3, 3, -3, -3), index.data(BarFraction).toDouble(),
          BarLook(index.data(BarKind).toInt()), opt.palette, label);
}
