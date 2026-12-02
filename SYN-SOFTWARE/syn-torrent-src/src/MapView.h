// The dashboard: the swarm drawn the way SYN-MAP draws the system. A
// world map with a node where the peers are and a line from each to this
// machine (lit and moving while data flows on it), beside it the
// countries they are in and the throughput of the last two minutes.
#pragma once

#include "Engine.h"

#include <QList>
#include <QTimer>
#include <QWidget>

class MapView : public QWidget {
  Q_OBJECT
public:
  explicit MapView(QWidget *parent = nullptr);

  void setPeers(const QList<PeerRow> &peers);
  // Where this machine is; !ok while that isn't known.
  void setHome(const GeoHit &home);
  void setGeoAvailable(bool available);
  // One sample a second.
  void addRates(int down, int up);
  // Ring the node this peer is in (a GeoHit::key()); empty for none.
  void setHighlight(const QString &key);

protected:
  void paintEvent(QPaintEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void leaveEvent(QEvent *) override;
  void showEvent(QShowEvent *) override;
  void hideEvent(QHideEvent *) override;

private:
  struct Node {
    QString key, cc, place;
    double lat = 0, lon = 0;
    int count = 0, down = 0, up = 0;
    QList<int> peers;   // indexes into m_peers
    QPointF at;         // where it was last drawn
  };
  struct CountryTally {
    QString cc, name;
    int count = 0, down = 0, up = 0;
  };

  struct Layout { QRectF map, countries, graph; };
  Layout layout() const;
  QPointF project(const QRectF &map, double lat, double lon) const;
  void paintBoxes(QPainter &p, const QRectF &countries, const QRectF &graph);
  void paintMap(QPainter &p, const QRectF &r);
  void box(QPainter &p, const QRectF &r, const QString &title) const;
  int nodeAt(const QPointF &pos) const;
  void animate();

  QList<PeerRow> m_peers;
  QList<Node> m_nodes;
  QList<CountryTally> m_countries;
  int m_unplaced = 0;
  GeoHit m_home;
  bool m_geo = false;
  QList<int> m_downHist, m_upHist;
  QString m_highlight;
  int m_hover = -1;
  QTimer m_anim;
  double m_phase = 0;
};
