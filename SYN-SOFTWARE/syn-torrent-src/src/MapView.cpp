#include "MapView.h"

#include "Syn.h"
#include "World.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace {
const int kSide = 250;         // the left column, and the graph's width in the strip
const int kStripMin = 120;     // the least height of the bottom strip
const int kHistory = 120;      // seconds of throughput kept
const double kLatTop = 84.0, kLatBottom = -58.0;
}  // namespace

MapView::MapView(QWidget *parent) : QWidget(parent) {
  setMouseTracking(true);
  setMinimumSize(520, 240);
  m_anim.setInterval(60);
  connect(&m_anim, &QTimer::timeout, this, &MapView::animate);
}

void MapView::setGeoAvailable(bool available) {
  m_geo = available;
  update();
}

void MapView::setHome(const GeoHit &home) {
  m_home = home;
  update();
}

void MapView::setHighlight(const QString &key) {
  m_highlight = key;
  update();
}

void MapView::addRates(int down, int up) {
  m_downHist << down;
  m_upHist << up;
  while (m_downHist.size() > kHistory) m_downHist.removeFirst();
  while (m_upHist.size() > kHistory) m_upHist.removeFirst();
  update();
}

void MapView::setPeers(const QList<PeerRow> &peers) {
  const QString hovered = m_hover >= 0 && m_hover < m_nodes.size() ? m_nodes[m_hover].key : QString();
  m_peers = peers;
  m_nodes.clear();
  m_countries.clear();
  m_unplaced = 0;
  QHash<QString, int> nodeOf, countryOf;
  for (int i = 0; i < m_peers.size(); ++i) {
    const PeerRow &pr = m_peers[i];
    if (!pr.geo.ok) {
      ++m_unplaced;
      continue;
    }
    const QString key = pr.geo.key();
    auto it = nodeOf.constFind(key);
    if (it == nodeOf.constEnd()) {
      Node n;
      n.key = key;
      n.cc = pr.geo.cc;
      n.place = pr.geo.place();
      n.lat = pr.geo.lat;
      n.lon = pr.geo.lon;
      it = nodeOf.insert(key, int(m_nodes.size()));
      m_nodes << n;
    }
    Node &n = m_nodes[it.value()];
    ++n.count;
    n.down += pr.down;
    n.up += pr.up;
    n.peers << i;

    auto ct = countryOf.constFind(pr.geo.cc);
    if (ct == countryOf.constEnd()) {
      CountryTally t;
      t.cc = pr.geo.cc;
      t.name = pr.geo.country;
      ct = countryOf.insert(pr.geo.cc, int(m_countries.size()));
      m_countries << t;
    }
    CountryTally &t = m_countries[ct.value()];
    ++t.count;
    t.down += pr.down;
    t.up += pr.up;
  }
  std::sort(m_countries.begin(), m_countries.end(), [](const CountryTally &a, const CountryTally &b) {
    return a.count != b.count ? a.count > b.count : a.cc < b.cc;
  });
  // Big nodes first, so the small ones are drawn (and found) on top.
  std::sort(m_nodes.begin(), m_nodes.end(), [](const Node &a, const Node &b) {
    return a.count != b.count ? a.count > b.count : a.key < b.key;
  });
  m_hover = -1;
  for (int i = 0; i < m_nodes.size(); ++i)
    if (m_nodes[i].key == hovered) m_hover = i;

  bool flowing = false;
  for (const Node &n : m_nodes) flowing = flowing || n.down > 0 || n.up > 0;
  if (flowing && isVisible() && !m_anim.isActive()) m_anim.start();
  if (!flowing) m_anim.stop();
  update();
}

void MapView::animate() {
  m_phase += 1.0;
  update();
}

void MapView::showEvent(QShowEvent *) {}
void MapView::hideEvent(QHideEvent *) { m_anim.stop(); }

// The map keeps its shape, so one of two layouts wastes less: the two
// boxes in a column on the left (a wide view), or in a strip along the
// bottom (a tall one). Whichever leaves the map bigger.
MapView::Layout MapView::layout() const {
  const double aspect = 360.0 / (kLatTop - kLatBottom);
  auto fit = [&](const QRectF &avail) {
    double w = qMax(0.0, avail.width()), h = w / aspect;
    if (h > avail.height()) {
      h = qMax(0.0, avail.height());
      w = h * aspect;
    }
    return QRectF(avail.center().x() - w / 2, avail.top(), w, h);
  };
  const double pad = 8, half = fontMetrics().height() / 2.0;
  const QRectF all(pad, pad, width() - 2 * pad, height() - 2 * pad);

  Layout side;
  side.map = fit(QRectF(all.left() + kSide, all.top(), all.width() - kSide, all.height()));
  side.map.moveTop(all.center().y() - side.map.height() / 2);
  const double graphH = qBound(70.0, all.height() * 0.34, 130.0);
  side.countries = QRectF(all.left(), all.top() + half, kSide - pad, all.height() - graphH - 14 - half);
  side.graph = QRectF(all.left(), all.bottom() - graphH, kSide - pad, graphH);

  Layout strip;
  strip.map = fit(QRectF(all.left(), all.top(), all.width(), all.height() - kStripMin - pad - half));
  const double top = strip.map.bottom() + pad + half;
  strip.graph = QRectF(all.left(), top, kSide - pad, all.bottom() - top);
  strip.countries = QRectF(all.left() + kSide, top, all.width() - kSide, all.bottom() - top);

  return strip.map.width() > side.map.width() ? strip : side;
}

QPointF MapView::project(const QRectF &m, double lat, double lon) const {
  return QPointF(m.left() + (lon + 180.0) / 360.0 * m.width(),
                 m.top() + (kLatTop - qBound(kLatBottom, lat, kLatTop)) / (kLatTop - kLatBottom) * m.height());
}

// A rounded box with its title set into the top edge: SYN-MAP's clusters.
void MapView::box(QPainter &p, const QRectF &r, const QString &title) const {
  const Syn c = Syn::from(palette());
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(QPen(c.border, 1.2));
  p.setBrush(c.bgAlt);
  p.drawRoundedRect(r, 6, 6);
  QFont bold = font();
  bold.setBold(true);
  p.setFont(bold);
  const QFontMetrics fm(bold);
  const QRectF label(r.left() + 10, r.top() - fm.height() / 2.0, fm.horizontalAdvance(title) + 12, fm.height());
  p.fillRect(label, c.bg);
  p.setPen(c.accent);
  p.drawText(label, Qt::AlignCenter, title);
  p.setFont(font());
}

void MapView::paintEvent(QPaintEvent *) {
  QPainter p(this);
  const Syn c = Syn::from(palette());
  p.fillRect(rect(), c.bg);
  const Layout l = layout();
  paintBoxes(p, l.countries, l.graph);
  paintMap(p, l.map);
}

void MapView::paintBoxes(QPainter &p, const QRectF &top, const QRectF &bottom) {
  const Syn c = Syn::from(palette());
  const QFontMetrics fm(font());
  const int row = fm.height() + 5;

  // ---- peers by country ----
  box(p, top, tr("PEERS BY COUNTRY"));
  p.setRenderHint(QPainter::Antialiasing, false);
  const QRectF list = top.adjusted(8, fm.height() / 2.0 + 6, -8, -6);
  // As many columns as fit, filled top to bottom, left to right.
  const int perCol = qMax(1, int(list.height()) / row);
  const int cols = qMax(1, int(list.width() + 12) / 222);
  const double colW = (list.width() - 12.0 * (cols - 1)) / cols;
  const int fits = perCol * cols;
  const int most = m_countries.isEmpty() ? 1 : m_countries.first().count;
  int shown = 0;
  for (int i = 0; i < m_countries.size() && shown < fits; ++i, ++shown) {
    const double x = list.left() + (shown / perCol) * (colW + 12), y = list.top() + (shown % perCol) * row;
    // The last place that fits says how many more there are.
    if (shown == fits - 1 && m_countries.size() > fits) {
      p.setPen(c.border);
      p.drawText(QRectF(x, y, colW, row), Qt::AlignLeft | Qt::AlignVCenter,
                 tr("+ %1 more").arg(m_countries.size() - shown));
      break;
    }
    const CountryTally &t = m_countries[i];
    const QRectF line(x, y, colW, row - 1);
    const bool flowing = t.down > 0 || t.up > 0;
    p.fillRect(QRectF(line.left(), line.top(), line.width() * t.count / most, line.height()),
               flowing ? c.accentDim : c.panel);
    p.setPen(flowing ? c.accent : c.border);
    p.drawLine(line.bottomLeft(), QPointF(line.left() + line.width() * t.count / most, line.bottom()));
    p.setPen(c.text);
    const QString count = QString::number(t.count);
    p.drawText(line.adjusted(4, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, count);
    p.drawText(line.adjusted(4, 0, -fm.horizontalAdvance(count) - 12, 0), Qt::AlignLeft | Qt::AlignVCenter,
               fm.elidedText(t.cc + QStringLiteral("  ") + t.name, Qt::ElideRight,
                             int(line.width()) - fm.horizontalAdvance(count) - 16));
  }
  if (m_countries.isEmpty()) {
    p.setPen(c.border);
    p.drawText(list, Qt::AlignCenter, m_geo ? tr("no peers yet") : tr("no GeoIP database"));
  }

  // ---- throughput ----
  box(p, bottom, tr("THROUGHPUT"));
  const QRectF g = bottom.adjusted(8, fm.height() / 2.0 + 6 + fm.height(), -8, -8);
  int peak = 1;
  for (int v : m_downHist) peak = qMax(peak, v);
  for (int v : m_upHist) peak = qMax(peak, v);
  p.setPen(c.accent);
  p.drawText(QRectF(g.left(), g.top() - fm.height() - 2, g.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("↓ ") + (m_downHist.isEmpty() || m_downHist.last() == 0 ? QStringLiteral("0")
                                                                                     : fmtRate(m_downHist.last())));
  p.setPen(c.text);
  p.drawText(QRectF(g.left(), g.top() - fm.height() - 2, g.width(), fm.height()), Qt::AlignRight | Qt::AlignVCenter,
             QStringLiteral("↑ ") + (m_upHist.isEmpty() || m_upHist.last() == 0 ? QStringLiteral("0")
                                                                                 : fmtRate(m_upHist.last())));
  p.setPen(QPen(c.panel, 1));
  for (int i = 0; i <= 2; ++i) p.drawLine(QPointF(g.left(), g.top() + g.height() * i / 2), QPointF(g.right(), g.top() + g.height() * i / 2));
  p.setRenderHint(QPainter::Antialiasing, true);
  auto plot = [&](const QList<int> &hist, const QColor &line, bool filled) {
    if (hist.size() < 2) return;
    QPainterPath path;
    const double step = g.width() / (kHistory - 1);
    const double x0 = g.right() - step * (hist.size() - 1);
    for (int i = 0; i < hist.size(); ++i) {
      const QPointF pt(x0 + step * i, g.bottom() - g.height() * hist[i] / peak);
      i == 0 ? path.moveTo(pt) : path.lineTo(pt);
    }
    if (filled) {
      QPainterPath area = path;
      area.lineTo(g.right(), g.bottom());
      area.lineTo(x0, g.bottom());
      area.closeSubpath();
      QColor fill = line;
      fill.setAlphaF(0.22);
      p.fillPath(area, fill);
    }
    p.setPen(QPen(line, 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
  };
  plot(m_downHist, c.accent, true);
  plot(m_upHist, c.text, false);
}

void MapView::paintMap(QPainter &p, const QRectF &m) {
  const Syn c = Syn::from(palette());
  const QFontMetrics fm(font());
  p.setRenderHint(QPainter::Antialiasing, true);

  // The graticule, then the land.
  p.setPen(QPen(c.bgAlt, 1));
  for (int lon = -150; lon <= 150; lon += 30)
    p.drawLine(project(m, kLatTop, lon), project(m, kLatBottom, lon));
  for (int lat = -30; lat <= 60; lat += 30)
    p.drawLine(project(m, lat, -180), project(m, lat, 180));
  p.setPen(QPen(c.border, 1));
  p.setBrush(c.bgAlt);
  for (const QPolygonF &ring : World::get().land()) {
    QPolygonF poly;
    poly.reserve(ring.size());
    for (const QPointF &pt : ring) poly << project(m, pt.y(), pt.x());
    p.drawPolygon(poly);
  }

  const bool haveHome = m_home.ok;
  const QPointF home = haveHome ? project(m, m_home.lat, m_home.lon) : QPointF();
  for (Node &n : m_nodes) n.at = project(m, n.lat, n.lon);

  // The lines: quiet ones first, the ones carrying data over them.
  auto arc = [&](const QPointF &from, const QPointF &to) {
    const QPointF mid = (from + to) / 2;
    const double len = std::hypot(to.x() - from.x(), to.y() - from.y());
    QPainterPath path(from);
    path.quadTo(QPointF(mid.x(), mid.y() - len * 0.22), to);
    return path;
  };
  if (haveHome) {
    p.setBrush(Qt::NoBrush);
    for (const Node &n : m_nodes) {
      if (n.down > 0 || n.up > 0) continue;
      p.setPen(QPen(c.accentDim, 1.0));
      p.drawPath(arc(home, n.at));
    }
    for (const Node &n : m_nodes) {
      if (n.down <= 0 && n.up <= 0) continue;
      // Dashes run the way the data does: toward here when downloading.
      const bool inbound = n.down >= n.up;
      QPen pen(c.accent, inbound ? 1.8 : 1.4);
      pen.setDashPattern({5, 4});
      pen.setDashOffset(-m_phase);
      p.setPen(pen);
      p.drawPath(inbound ? arc(n.at, home) : arc(home, n.at));
    }
  }

  // The nodes.
  int labels = 0;
  for (int i = 0; i < m_nodes.size(); ++i) {
    const Node &n = m_nodes[i];
    const bool flowing = n.down > 0 || n.up > 0;
    const double radius = 2.5 + std::sqrt(double(n.count)) * 1.6;
    if (n.key == m_highlight || i == m_hover) {
      p.setPen(QPen(c.text, 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(n.at, radius + 4, radius + 4);
    }
    p.setPen(QPen(flowing ? c.text : c.accent, 1.2));
    p.setBrush(flowing ? c.accent : c.panel);
    p.drawEllipse(n.at, radius, radius);

    // A label on the biggest, and on the one under the mouse.
    if (labels < 14 || i == m_hover || n.key == m_highlight) {
      ++labels;
      const QString text = QStringLiteral("%1 %2").arg(n.cc).arg(n.count);
      QRectF lr(0, 0, fm.horizontalAdvance(text) + 8, fm.height() + 2);
      lr.moveCenter(QPointF(n.at.x(), n.at.y() + radius + 3 + lr.height() / 2));
      if (lr.right() > m.right()) lr.moveRight(m.right());
      if (lr.left() < m.left()) lr.moveLeft(m.left());
      p.setPen(QPen(flowing ? c.accent : c.border, 1));
      p.setBrush(c.bg);
      p.drawRoundedRect(lr, 3, 3);
      p.setPen(c.text);
      p.drawText(lr, Qt::AlignCenter, text);
    }
  }

  // This machine: SYN-MAP's "running now" box.
  if (haveHome) {
    QFont bold = font();
    bold.setBold(true);
    p.setFont(bold);
    const QString text = tr("YOU · %1").arg(m_home.cc);
    QRectF hr(0, 0, QFontMetrics(bold).horizontalAdvance(text) + 12, fm.height() + 6);
    hr.moveCenter(QPointF(home.x(), home.y() - hr.height() / 2 - 6));
    p.setPen(QPen(c.accent, 2.5));
    p.setBrush(c.panel);
    p.drawRoundedRect(hr, 4, 4);
    p.setPen(c.text);
    p.drawText(hr, Qt::AlignCenter, text);
    p.setFont(font());
    p.setPen(QPen(c.text, 1.2));
    p.setBrush(c.accent);
    p.drawRect(QRectF(home.x() - 3.5, home.y() - 3.5, 7, 7));
  }

  // The caption, top left of the map.
  QString caption = tr("PEER MAP  ·  %1 peers  ·  %2 countries").arg(m_peers.size()).arg(m_countries.size());
  if (m_unplaced > 0 && m_geo) caption += tr("  ·  %1 not placed").arg(m_unplaced);
  QFont bold = font();
  bold.setBold(true);
  p.setFont(bold);
  p.setPen(c.accent);
  p.drawText(QRectF(m.left() + 6, m.top() + 2, m.width() - 12, fm.height() + 4), Qt::AlignLeft | Qt::AlignVCenter, caption);
  if (!m_geo) {
    p.setPen(c.urgent);
    p.drawText(m, Qt::AlignCenter, tr("NO GEOIP DATABASE\npress GEOIP to fetch one"));
  }
  p.setFont(font());
}

int MapView::nodeAt(const QPointF &pos) const {
  int best = -1;
  double bestD = 14.0;
  // Backwards: the small nodes are last, and drawn on top.
  for (int i = int(m_nodes.size()) - 1; i >= 0; --i) {
    const double d = std::hypot(m_nodes[i].at.x() - pos.x(), m_nodes[i].at.y() - pos.y());
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

void MapView::mouseMoveEvent(QMouseEvent *e) {
  const int hit = nodeAt(e->position());
  if (hit != m_hover) {
    m_hover = hit;
    update();
  }
  if (hit < 0) {
    QToolTip::hideText();
    return;
  }
  const Node &n = m_nodes[hit];
  QStringList lines;
  lines << QStringLiteral("%1  ·  %2").arg(n.place, tr("%n peer(s)", nullptr, n.count));
  if (n.down > 0 || n.up > 0)
    lines << QStringLiteral("↓ %1   ↑ %2").arg(n.down > 0 ? fmtRate(n.down) : QStringLiteral("0"),
                                                n.up > 0 ? fmtRate(n.up) : QStringLiteral("0"));
  for (int i = 0; i < n.peers.size() && i < 10; ++i) {
    const PeerRow &pr = m_peers[n.peers[i]];
    lines << QStringLiteral("%1  %2").arg(pr.ip, pr.client);
  }
  if (n.peers.size() > 10) lines << tr("+ %1 more").arg(n.peers.size() - 10);
  QToolTip::showText(e->globalPosition().toPoint(), lines.join(QLatin1Char('\n')), this);
}

void MapView::leaveEvent(QEvent *) {
  if (m_hover != -1) {
    m_hover = -1;
    update();
  }
}
