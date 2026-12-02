#include "MapView.h"

#include "Syn.h"
#include "World.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {
const int kSide = 250;         // the throughput box's width
const int kHistory = 120;      // seconds of throughput kept
const double kLatTop = 84.0, kLatBottom = -58.0;
const double kMaxScale = 400.0;
}  // namespace

MapView::MapView(QWidget *parent) : QWidget(parent) {
  setMouseTracking(true);
  setMinimumSize(520, 300);
  m_anim.setInterval(60);
  connect(&m_anim, &QTimer::timeout, this, &MapView::animate);
}

void MapView::setGeoAvailable(bool available) {
  m_geo = available;
  update();
}

void MapView::setHighlightHop(int ttl) {
  m_hiHop = ttl;
  update();
}

void MapView::addRates(int down, int up) {
  m_downHist << down;
  m_upHist << up;
  while (m_downHist.size() > kHistory) m_downHist.removeFirst();
  while (m_upHist.size() > kHistory) m_upHist.removeFirst();
  update();
}

void MapView::setData(const QList<HostRow> &hosts, const QString &selected, const GeoHit &home) {
  const bool changed = selected != m_selected;
  m_hosts = hosts;
  m_selected = selected;
  m_home = home;
  // A newly selected host is looked at; nothing selected, the world.
  if (changed && !selected.isEmpty()) m_fit = Route;
  else if (changed && m_fit == Route) m_fit = World;
  if (changed) m_hiHop = 0;
  bool flowing = false;
  for (const HostRow &h : std::as_const(m_hosts)) flowing = flowing || h.rateIn > 0 || h.rateOut > 0;
  if (flowing && isVisible() && !m_anim.isActive()) m_anim.start();
  if (!flowing) m_anim.stop();
  update();
}

void MapView::fitWorld() {
  m_fit = World;
  update();
}

void MapView::fitRoute() {
  m_fit = m_selected.isEmpty() ? World : Route;
  update();
}

void MapView::animate() {
  m_phase += 1.0;
  update();
}

void MapView::hideEvent(QHideEvent *) { m_anim.stop(); }

const HostRow *MapView::selectedHost() const {
  for (const HostRow &h : m_hosts)
    if (h.ip == m_selected) return &h;
  return nullptr;
}

MapView::Layout MapView::layout() const {
  const double pad = 8, half = fontMetrics().height() / 2.0;
  const QRectF all(pad, pad, width() - 2 * pad, height() - 2 * pad);
  const double stripH = qBound(104.0, all.height() * 0.24, 150.0);
  Layout l;
  l.map = QRectF(all.left(), all.top(), all.width(), all.height() - stripH - pad - half);
  const double top = l.map.bottom() + pad + half;
  l.graph = QRectF(all.left(), top, kSide - pad, all.bottom() - top);
  l.chart = QRectF(all.left() + kSide, top, all.width() - kSide, all.bottom() - top);
  return l;
}

QPointF MapView::project(const QRectF &m, double lat, double lon) const {
  return QPointF(m.center().x() + (lon - m_lon) * m_scale, m.center().y() - (lat - m_lat) * m_scale);
}

QList<MapView::Point> MapView::routePoints(const HostRow &h, bool *gapToHost) const {
  QList<Point> pts;
  QList<bool> known;
  auto add = [&](bool ok, double lat, double lon) {
    Point pt;
    pt.lat = lat;
    pt.lon = lon;
    pt.real = ok;
    pts << pt;
    known << ok;
  };
  add(m_home.ok, m_home.lat, m_home.lon);
  for (const Hop &hop : h.hops) add(hop.placed(), hop.geo.lat, hop.geo.lon);
  const bool gap = h.placed() && (h.hops.isEmpty() || !h.hops.last().dest);
  if (gap) add(true, h.geo.lat, h.geo.lon);
  if (gapToHost) *gapToHost = gap;

  // The ones with no place: spread evenly between the known either side;
  // at an end, on top of the nearest known.
  int prev = -1;
  for (int i = 0; i <= pts.size(); ++i) {
    if (i < pts.size() && !known[i]) continue;
    const int from = prev, to = i < pts.size() ? i : -1;
    for (int k = from + 1; k < i; ++k) {
      if (from < 0 && to < 0) break;
      if (from < 0) {
        pts[k].lat = pts[to].lat;
        pts[k].lon = pts[to].lon;
      } else if (to < 0) {
        pts[k].lat = pts[from].lat;
        pts[k].lon = pts[from].lon;
      } else {
        const double t = double(k - from) / double(to - from);
        pts[k].lat = pts[from].lat + (pts[to].lat - pts[from].lat) * t;
        pts[k].lon = pts[from].lon + (pts[to].lon - pts[from].lon) * t;
      }
    }
    prev = i;
  }
  if (!known.contains(true)) pts.clear();
  return pts;
}

void MapView::applyFit(const QRectF &m) {
  const double world = qMin(m.width() / 360.0, m.height() / (kLatTop - kLatBottom));
  if (m_fit == Route) {
    const HostRow *h = selectedHost();
    const QList<Point> pts = h ? routePoints(*h, nullptr) : QList<Point>();
    if (pts.isEmpty()) {
      m_fit = World;
    } else {
      double latMin = 90, latMax = -90, lonMin = 180, lonMax = -180;
      for (const Point &pt : pts) {
        latMin = qMin(latMin, pt.lat);
        latMax = qMax(latMax, pt.lat);
        lonMin = qMin(lonMin, pt.lon);
        lonMax = qMax(lonMax, pt.lon);
      }
      m_lat = (latMin + latMax) / 2;
      m_lon = (lonMin + lonMax) / 2;
      // Room around it, and never so close that the land around it
      // can't be told: a route inside one city shows its country.
      const double dLon = qMax(30.0, (lonMax - lonMin) * 1.35), dLat = qMax(14.0, (latMax - latMin) * 1.5);
      m_scale = qMax(world, qMin(m.width() / dLon, m.height() / dLat));
    }
  }
  if (m_fit == World) {
    m_scale = world;
    m_lat = (kLatTop + kLatBottom) / 2;
    m_lon = 0;
  }
  m_scale = qBound(world * 0.9, m_scale, kMaxScale);
  m_lat = qBound(kLatBottom, m_lat, kLatTop);
  m_lon = qBound(-180.0, m_lon, 180.0);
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
  const QString shown = fm.elidedText(title, Qt::ElideRight, int(r.width()) - 32);
  const QRectF label(r.left() + 10, r.top() - fm.height() / 2.0, fm.horizontalAdvance(shown) + 12, fm.height());
  p.fillRect(label, c.bg);
  p.setPen(c.accent);
  p.drawText(label, Qt::AlignCenter, shown);
  p.setFont(font());
}

void MapView::paintEvent(QPaintEvent *) {
  QPainter p(this);
  const Syn c = Syn::from(palette());
  p.fillRect(rect(), c.bg);
  const Layout l = layout();
  applyFit(l.map);
  paintMap(p, l.map);
  paintGraph(p, l.graph);
  paintChart(p, l.chart);
}

void MapView::paintMap(QPainter &p, const QRectF &m) {
  const Syn c = Syn::from(palette());
  const QFontMetrics fm(font());
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(QPen(c.border, 1.2));
  p.setBrush(c.bg);
  p.drawRoundedRect(m, 6, 6);
  p.setClipRect(m.adjusted(1, 1, -1, -1));

  // The graticule, then the land.
  p.setPen(QPen(c.bgAlt, 1));
  for (int lon = -180; lon <= 180; lon += 30) p.drawLine(project(m, kLatTop, lon), project(m, kLatBottom, lon));
  for (int lat = -30; lat <= 60; lat += 30) p.drawLine(project(m, lat, -180), project(m, lat, 180));
  p.setPen(QPen(c.border, 1));
  p.setBrush(c.bgAlt);
  for (const QPolygonF &ring : World::get().land()) {
    QPolygonF poly;
    poly.reserve(ring.size());
    for (const QPointF &pt : ring) poly << project(m, pt.y(), pt.x());
    if (poly.boundingRect().intersects(m)) p.drawPolygon(poly);
  }

  const HostRow *sel = selectedHost();
  int traced = 0, unplaced = 0;

  // Every other host's route, through the hops that have a place: the
  // quiet ones first, the ones carrying data over them.
  p.setBrush(Qt::NoBrush);
  for (int pass = 0; pass < 2; ++pass) {
    for (const HostRow &h : std::as_const(m_hosts)) {
      const bool flowing = h.rateIn > 0 || h.rateOut > 0;
      if (h.hops.isEmpty() || &h == sel || flowing != (pass == 1)) continue;
      QPolygonF line;
      if (m_home.ok) line << project(m, m_home.lat, m_home.lon);
      for (const Hop &hop : h.hops)
        if (hop.placed()) line << project(m, hop.geo.lat, hop.geo.lon);
      if (h.placed()) line << project(m, h.geo.lat, h.geo.lon);
      if (line.size() < 2) continue;
      if (flowing) {
        // Dashes run the way the data does: toward here when it's coming in.
        QPen pen(c.accent, 1.4);
        pen.setDashPattern({5, 4});
        pen.setDashOffset(h.rateIn >= h.rateOut ? m_phase : -m_phase);
        p.setPen(pen);
      } else {
        p.setPen(QPen(c.accentDim, 1.0));
      }
      p.drawPolyline(line);
    }
  }

  // The hosts.
  m_dots.clear();
  for (int i = 0; i < m_hosts.size(); ++i) {
    const HostRow &h = m_hosts[i];
    if (!h.hops.isEmpty()) ++traced;
    if (!h.placed()) {
      ++unplaced;
      continue;
    }
    Dot d;
    d.host = i;
    d.at = project(m, h.geo.lat, h.geo.lon);
    d.r = 2.5 + std::sqrt(double(qMax(1, h.conns))) * 1.3;
    m_dots << d;
  }
  for (int i = 0; i < m_dots.size(); ++i) {
    const Dot &d = m_dots[i];
    const HostRow &h = m_hosts[d.host];
    if (&h == sel) continue;
    const bool flowing = h.rateIn > 0 || h.rateOut > 0;
    if (i == m_hoverDot) {
      p.setPen(QPen(c.text, 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(d.at, d.r + 4, d.r + 4);
    }
    p.setPen(QPen(!h.live ? c.border : (flowing ? c.text : c.accent), 1.2));
    p.setBrush(flowing ? c.accent : c.panel);
    p.drawEllipse(d.at, d.r, d.r);
  }

  // This machine: SYN-MAP's "running now" box.
  QRectF homeBox;
  if (m_home.ok) {
    const QPointF home = project(m, m_home.lat, m_home.lon);
    QFont bold = font();
    bold.setBold(true);
    p.setFont(bold);
    const QString text = m_home.cc.isEmpty() ? tr("YOU") : tr("YOU · %1").arg(m_home.cc);
    QRectF hr(0, 0, QFontMetrics(bold).horizontalAdvance(text) + 12, fm.height() + 6);
    hr.moveCenter(QPointF(home.x(), home.y() - hr.height() / 2 - 12));
    homeBox = hr;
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

  // The selected route, hop by hop.
  m_stops.clear();
  if (sel) {
    bool gap = false;
    const QList<Point> pts = routePoints(*sel, &gap);
    if (!pts.isEmpty()) {
      QList<QPointF> at;
      for (const Point &pt : pts) at << project(m, pt.lat, pt.lon);
      const int hops = int(sel->hops.size());
      const bool flowing = sel->rateIn > 0 || sel->rateOut > 0;
      QPainterPath path(at[0]);
      for (int i = 1; i <= hops; ++i) path.lineTo(at[i]);
      QPen pen(c.accent, 2.4);
      if (flowing) {
        pen.setDashPattern({4, 2.5});
        pen.setDashOffset(sel->rateIn >= sel->rateOut ? m_phase / 2 : -m_phase / 2);
      }
      p.setBrush(Qt::NoBrush);
      p.setPen(pen);
      p.drawPath(path);
      if (gap) {
        // Past the last hop that answers, the way isn't known: only
        // where it ends up.
        QPen dots(c.accent, 1.6, Qt::DotLine);
        p.setPen(dots);
        p.drawLine(at[hops], at[hops + 1]);
        p.setPen(QPen(c.text, 1.4));
        p.setBrush(c.accent);
        p.drawEllipse(at[hops + 1], 5, 5);
      }

      // Hops drawn at the same spot are one node, numbered "3–7".
      // A hop that never answered says nothing about where it is, and
      // isn't a node: the numbers skip it.
      for (int i = 1; i <= hops; ++i) {
        const Hop &hop = sel->hops[i - 1];
        if (hop.ip.isEmpty()) continue;
        if (!m_stops.isEmpty() &&
            std::hypot(at[i].x() - m_stops.last().at.x(), at[i].y() - m_stops.last().at.y()) < 14) {
          m_stops.last().last = i;
          m_stops.last().real = m_stops.last().real || pts[i].real;
          m_stops.last().dest = hop.dest;
          continue;
        }
        Stop s;
        s.first = s.last = i;
        s.at = at[i];
        s.real = pts[i].real;
        s.dest = hop.dest;
        m_stops << s;
      }
      QFont small = font();
      small.setPointSizeF(font().pointSizeF() * 0.85);
      const QFontMetrics sm(small);
      // The nodes, then what each is called: where it is, said once per
      // place along the way, and the host's own name at the end. A name
      // goes under its node, over it if that's taken, nowhere if both are.
      for (int i = 0; i < m_stops.size(); ++i) {
        Stop &s = m_stops[i];
        const QString num = s.first == s.last ? QString::number(s.first) : QStringLiteral("%1–%2").arg(s.first).arg(s.last);
        const double w = qMax(double(sm.height()) + 4, sm.horizontalAdvance(num) + 9.0);
        s.box = QRectF(0, 0, w, sm.height() + 4);
        s.box.moveCenter(s.at);
        const bool hot = i == m_hoverStop || (m_hiHop >= s.first && m_hiHop <= s.last);
        if (hot) {
          p.setPen(QPen(c.text, 1.5));
          p.setBrush(Qt::NoBrush);
          p.drawRoundedRect(s.box.adjusted(-3.5, -3.5, 3.5, 3.5), s.box.height() / 2 + 3, s.box.height() / 2 + 3);
        }
        p.setPen(s.real ? QPen(c.accent, 1.5) : QPen(c.border, 1.2, Qt::DashLine));
        p.setBrush(s.dest ? c.accent : (s.real ? c.panel : c.bg));
        p.drawRoundedRect(s.box, s.box.height() / 2, s.box.height() / 2);
        p.setFont(small);
        p.setPen(s.dest ? c.bg : (s.real ? c.text : c.border));
        p.drawText(s.box, Qt::AlignCenter, num);
      }
      QList<QRectF> taken;
      for (const Stop &s : std::as_const(m_stops)) taken << s.box;
      if (homeBox.isValid()) taken << homeBox;
      QString lastPlace;
      // The host's name first: it's the one that has to be there.
      QList<int> order;
      for (int i = int(m_stops.size()) - 1; i >= 0; --i)
        if (m_stops[i].dest) order << i;
      for (int i = 0; i < m_stops.size(); ++i)
        if (!m_stops[i].dest) order << i;
      for (int i : std::as_const(order)) {
        const Stop &s = m_stops[i];
        QString place;
        for (int k = s.first; k <= s.last; ++k) {
          const Hop &hop = sel->hops[k - 1];
          if (hop.placed()) place = hop.geo.city.isEmpty() ? hop.geo.country : hop.geo.city;
        }
        if (s.dest) place = sel->label();
        if (place.isEmpty() || (!s.dest && place == lastPlace)) continue;
        if (!s.dest) lastPlace = place;
        QFont f = small;
        f.setBold(s.dest);
        const QFontMetrics pm(f);
        QRectF lr(0, 0, pm.horizontalAdvance(place) + 8, pm.height() + 2);
        bool fits = false;
        for (int side = 0; side < 2 && !fits; ++side) {
          lr.moveCenter(QPointF(s.at.x(), side == 0 ? s.box.bottom() + 3 + lr.height() / 2 : s.box.top() - 3 - lr.height() / 2));
          if (lr.right() > m.right() - 2) lr.moveRight(m.right() - 2);
          if (lr.left() < m.left() + 2) lr.moveLeft(m.left() + 2);
          fits = true;
          for (const QRectF &t : std::as_const(taken)) fits = fits && !t.intersects(lr);
        }
        if (!fits && !s.dest) continue;
        taken << lr;
        p.setPen(QPen(s.dest ? c.accent : c.border, 1));
        p.setBrush(c.bg);
        p.drawRoundedRect(lr, 3, 3);
        p.setFont(f);
        p.setPen(c.text);
        p.drawText(lr, Qt::AlignCenter, place);
      }
      p.setFont(font());
    }
  }

  // The caption, top left of the map.
  QString caption = tr("ROUTES  ·  %1 hosts  ·  %2 traced").arg(m_hosts.size()).arg(traced);
  if (unplaced > 0 && m_geo) caption += tr("  ·  %1 not on the map").arg(unplaced);
  QFont bold = font();
  bold.setBold(true);
  p.setFont(bold);
  const QRectF cr(m.left() + 4, m.top() + 4, QFontMetrics(bold).horizontalAdvance(caption) + 12, fm.height() + 4);
  p.fillRect(cr, c.bg);
  p.setPen(c.accent);
  p.drawText(cr, Qt::AlignCenter, caption);
  if (!m_geo) {
    p.setPen(c.urgent);
    p.drawText(m, Qt::AlignCenter, tr("NO GEOIP DATABASE\npress GEOIP to fetch one"));
  } else if (!m_home.ok) {
    p.setPen(c.border);
    p.drawText(m.adjusted(8, 0, -8, -6), Qt::AlignBottom | Qt::AlignLeft, tr("where this machine is isn't known yet"));
  }
  p.setFont(font());
  p.restore();
}

void MapView::paintGraph(QPainter &p, const QRectF &r) {
  const Syn c = Syn::from(palette());
  const QFontMetrics fm(font());
  box(p, r, tr("THROUGHPUT"));
  const QRectF g = r.adjusted(8, fm.height() / 2.0 + 6 + fm.height(), -8, -8);
  int peak = 1;
  for (int v : m_downHist) peak = qMax(peak, v);
  for (int v : m_upHist) peak = qMax(peak, v);
  auto now = [](const QList<int> &hist) {
    return hist.isEmpty() || hist.last() == 0 ? QStringLiteral("0") : fmtRate(hist.last());
  };
  const QRectF head(g.left(), g.top() - fm.height() - 2, g.width(), fm.height());
  p.setPen(c.accent);
  p.drawText(head, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("↓ ") + now(m_downHist));
  p.setPen(c.text);
  p.drawText(head, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("↑ ") + now(m_upHist));
  p.setRenderHint(QPainter::Antialiasing, false);
  p.setPen(QPen(c.panel, 1));
  for (int i = 0; i <= 2; ++i)
    p.drawLine(QPointF(g.left(), g.top() + g.height() * i / 2), QPointF(g.right(), g.top() + g.height() * i / 2));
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

// How long each hop of the selected route takes to answer: a line
// through the averages, a bar from each hop's best to its worst.
void MapView::paintChart(QPainter &p, const QRectF &r) {
  const Syn c = Syn::from(palette());
  const QFontMetrics fm(font());
  const HostRow *h = selectedHost();
  box(p, r, h ? tr("ANSWER TIME BY HOP  ·  %1").arg(h->label()) : tr("ANSWER TIME BY HOP"));
  const QRectF g = r.adjusted(10, fm.height() / 2.0 + 8, -10, -(fm.height() + 6));
  if (!h || h->hops.isEmpty()) {
    p.setPen(c.border);
    p.drawText(r, Qt::AlignCenter,
               !h ? tr("select a host to watch its route")
                  : (h->state == HostRow::Unreached ? tr("nothing on the way answers") : tr("tracing…")));
    return;
  }
  const int n = int(h->hops.size());
  double peak = 1;
  for (const Hop &hop : h->hops) peak = qMax(peak, hop.worst);
  const double step = g.width() / n;
  auto x = [&](int i) { return g.left() + (i + 0.5) * step; };
  auto y = [&](double ms) { return g.bottom() - g.height() * ms / peak; };

  p.setRenderHint(QPainter::Antialiasing, false);
  p.setPen(QPen(c.panel, 1));
  for (int i = 0; i <= 2; ++i) p.drawLine(QPointF(g.left(), y(peak * i / 2)), QPointF(g.right(), y(peak * i / 2)));
  if (m_hiHop >= 1 && m_hiHop <= n)
    p.fillRect(QRectF(x(m_hiHop - 1) - step / 2, g.top(), step, g.height() + fm.height() + 2), c.panel);
  p.setPen(c.border);
  p.drawText(QRectF(g.left() + 2, g.top(), g.width(), fm.height()), Qt::AlignLeft | Qt::AlignTop, fmtMs(peak));

  // Hop numbers, as many as fit.
  const int every = qMax(1, int(std::ceil((fm.horizontalAdvance(QStringLiteral("00")) + 6) / step)));
  for (int i = 0; i < n; ++i) {
    if (i % every != 0 && i != n - 1) continue;
    if (i == n - 1 && every > 1 && (n - 1) % every != 0 && (n - 1) % every < every / 2 + 1 && n > 1) continue;
    p.setPen(h->hops[i].dest ? c.accent : c.border);
    p.drawText(QRectF(x(i) - 20, g.bottom() + 3, 40, fm.height()), Qt::AlignCenter, QString::number(i + 1));
  }

  p.setRenderHint(QPainter::Antialiasing, true);
  QPainterPath line;
  bool started = false;
  for (int i = 0; i < n; ++i) {
    const Hop &hop = h->hops[i];
    if (hop.recv == 0) continue;
    p.setPen(QPen(c.accentDim, qBound(2.0, step * 0.35, 7.0), Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(x(i), y(hop.best)), QPointF(x(i), y(hop.worst) - 1));
    const QPointF pt(x(i), y(hop.avg()));
    started ? line.lineTo(pt) : line.moveTo(pt);
    started = true;
  }
  p.setPen(QPen(c.accent, 1.5));
  p.setBrush(Qt::NoBrush);
  p.drawPath(line);
  for (int i = 0; i < n; ++i) {
    const Hop &hop = h->hops[i];
    if (hop.recv == 0) {
      // Never answered: a cross on the floor.
      p.setPen(QPen(c.border, 1.2));
      const QPointF at(x(i), g.bottom() - 4);
      p.drawLine(at + QPointF(-3, -3), at + QPointF(3, 3));
      p.drawLine(at + QPointF(-3, 3), at + QPointF(3, -3));
      continue;
    }
    p.setPen(QPen(c.bgAlt, 1));
    p.setBrush(hop.last < 0 ? c.urgent : (hop.dest ? c.text : c.accent));
    p.drawEllipse(QPointF(x(i), y(hop.avg())), 3, 3);
  }
}

// What's under the mouse: a hop node of the selected route before a
// host's dot.
QString MapView::tipAt(const QPointF &pos, int *dot, int *stop) const {
  *dot = *stop = -1;
  const HostRow *sel = selectedHost();
  for (int i = int(m_stops.size()) - 1; i >= 0 && sel; --i) {
    if (!m_stops[i].box.adjusted(-3, -3, 3, 3).contains(pos)) continue;
    *stop = i;
    QStringList lines;
    for (int k = m_stops[i].first; k <= m_stops[i].last && k <= sel->hops.size(); ++k) {
      const Hop &hop = sel->hops[k - 1];
      if (hop.ip.isEmpty()) {
        lines << tr("#%1  no answer").arg(k);
        continue;
      }
      QString l = QStringLiteral("#%1  %2").arg(k).arg(hop.name.isEmpty() ? hop.ip : hop.name + QStringLiteral("  ") + hop.ip);
      if (hop.geo.ok) l += QStringLiteral("  ·  ") + hop.geo.place() + (hop.doubt ? QStringLiteral(" ?") : QString());
      if (!hop.net.isEmpty()) l += QStringLiteral("  ·  ") + hop.net;
      l += QStringLiteral("  ·  ") + fmtMs(hop.avg());
      lines << l;
    }
    if (!m_stops[i].real) lines << tr("no place of its own: drawn between its neighbours");
    return lines.join(QLatin1Char('\n'));
  }
  double best = 12.0;
  for (int i = 0; i < m_dots.size(); ++i) {
    const double d = std::hypot(m_dots[i].at.x() - pos.x(), m_dots[i].at.y() - pos.y());
    if (d < best) {
      best = d;
      *dot = i;
    }
  }
  if (*dot < 0) return QString();
  // Everyone at that spot.
  QStringList lines;
  int more = 0;
  for (const Dot &d : m_dots) {
    if (std::hypot(d.at.x() - m_dots[*dot].at.x(), d.at.y() - m_dots[*dot].at.y()) > 3) continue;
    if (lines.size() >= 10) {
      ++more;
      continue;
    }
    const HostRow &h = m_hosts[d.host];
    QString l = h.label();
    if (!h.procs.isEmpty()) l += QStringLiteral("  ·  ") + h.procs.join(QStringLiteral(", "));
    if (h.rateIn > 0 || h.rateOut > 0)
      l += QStringLiteral("  ·  ↓ %1  ↑ %2").arg(h.rateIn > 0 ? fmtRate(h.rateIn) : QStringLiteral("0"),
                                                 h.rateOut > 0 ? fmtRate(h.rateOut) : QStringLiteral("0"));
    lines << l;
  }
  lines.prepend(m_hosts[m_dots[*dot].host].geo.place());
  if (more) lines << tr("+ %1 more").arg(more);
  return lines.join(QLatin1Char('\n'));
}

void MapView::mousePressEvent(QMouseEvent *e) {
  if (e->button() != Qt::LeftButton || !layout().map.contains(e->position())) return;
  m_dragging = true;
  m_moved = false;
  m_pressAt = e->position();
}

void MapView::mouseMoveEvent(QMouseEvent *e) {
  if (m_dragging) {
    const QPointF d = e->position() - m_pressAt;
    if (!m_moved && std::hypot(d.x(), d.y()) < 4) return;
    m_moved = true;
    m_fit = Free;
    m_lon -= d.x() / m_scale;
    m_lat += d.y() / m_scale;
    m_pressAt = e->position();
    QToolTip::hideText();
    update();
    return;
  }
  int dot, stop;
  const QString tip = tipAt(e->position(), &dot, &stop);
  if (dot != m_hoverDot || stop != m_hoverStop) {
    m_hoverDot = dot;
    m_hoverStop = stop;
    update();
  }
  if (tip.isEmpty()) QToolTip::hideText();
  else QToolTip::showText(e->globalPosition().toPoint(), tip, this);
}

void MapView::mouseReleaseEvent(QMouseEvent *e) {
  if (e->button() != Qt::LeftButton || !m_dragging) return;
  m_dragging = false;
  if (m_moved) return;
  int dot, stop;
  tipAt(e->position(), &dot, &stop);
  if (stop >= 0) emit hopClicked(m_stops[stop].first);
  else if (dot >= 0) emit hostClicked(m_hosts[m_dots[dot].host].ip);
}

void MapView::mouseDoubleClickEvent(QMouseEvent *e) {
  if (layout().map.contains(e->position())) fitRoute();
}

void MapView::wheelEvent(QWheelEvent *e) {
  const QRectF m = layout().map;
  if (!m.contains(e->position())) return;
  // What's under the mouse stays under it.
  const double lon = m_lon + (e->position().x() - m.center().x()) / m_scale;
  const double lat = m_lat - (e->position().y() - m.center().y()) / m_scale;
  const double world = qMin(m.width() / 360.0, m.height() / (kLatTop - kLatBottom));
  m_scale = qBound(world * 0.9, m_scale * std::pow(1.3, e->angleDelta().y() / 120.0), kMaxScale);
  m_lon = lon - (e->position().x() - m.center().x()) / m_scale;
  m_lat = lat + (e->position().y() - m.center().y()) / m_scale;
  m_fit = Free;
  update();
  e->accept();
}

void MapView::leaveEvent(QEvent *) {
  if (m_hoverDot != -1 || m_hoverStop != -1) {
    m_hoverDot = m_hoverStop = -1;
    update();
  }
}
