// The picture: the world, this machine on it, a dot for every host it
// is connected to, and the routes drawn hop by hop through where each
// router actually is. The selected host's route is lit, its hops
// numbered. Under the map, the throughput of the last two minutes and
// the selected route's answer times hop by hop.
//
// A hop with no place of its own (a private address, one the database
// is wrong about) is drawn hollow, part way between the hops either
// side that do have one. A hop that never answers isn't drawn.
//
// Wheel zooms, drag moves, a double click fits the selected route.
#pragma once

#include "Engine.h"

#include <QList>
#include <QTimer>
#include <QWidget>

class MapView : public QWidget {
  Q_OBJECT
public:
  explicit MapView(QWidget *parent = nullptr);

  void setData(const QList<HostRow> &hosts, const QString &selected, const GeoHit &home);
  void setGeoAvailable(bool available);
  // One sample a second.
  void addRates(int down, int up);
  // Ring this hop of the selected route; 0 for none.
  void setHighlightHop(int ttl);
  void fitWorld();
  void fitRoute();

signals:
  void hostClicked(const QString &ip);
  void hopClicked(int ttl);

protected:
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void mouseDoubleClickEvent(QMouseEvent *) override;
  void wheelEvent(QWheelEvent *) override;
  void leaveEvent(QEvent *) override;
  void hideEvent(QHideEvent *) override;

private:
  enum Fit { World, Route, Free };
  struct Point { double lat = 0, lon = 0; bool real = false; };
  struct Dot { int host = 0; QPointF at; double r = 0; };                    // a host on the map
  struct Stop { int first = 0, last = 0; QPointF at; QRectF box; bool real = false, dest = false; };
  struct Layout { QRectF map, graph, chart; };

  Layout layout() const;
  void applyFit(const QRectF &map);
  QPointF project(const QRectF &map, double lat, double lon) const;
  // Home, then each hop, then the host itself if the route stops short
  // of it; a point per entry, worked out for the ones with no place.
  QList<Point> routePoints(const HostRow &h, bool *gapToHost) const;
  const HostRow *selectedHost() const;
  void paintMap(QPainter &p, const QRectF &map);
  void paintGraph(QPainter &p, const QRectF &r);
  void paintChart(QPainter &p, const QRectF &r);
  void box(QPainter &p, const QRectF &r, const QString &title) const;
  QString tipAt(const QPointF &pos, int *dot, int *stop) const;
  void animate();

  QList<HostRow> m_hosts;
  QString m_selected;
  GeoHit m_home;
  bool m_geo = false;
  QList<int> m_downHist, m_upHist;
  int m_hiHop = 0;

  Fit m_fit = World;
  double m_lat = 13, m_lon = 0, m_scale = 2;   // the middle of the view; pixels per degree

  QList<Dot> m_dots;     // as last drawn
  QList<Stop> m_stops;
  int m_hoverDot = -1, m_hoverStop = -1;
  bool m_dragging = false, m_moved = false;
  QPointF m_pressAt;
  QTimer m_anim;
  double m_phase = 0;
};
