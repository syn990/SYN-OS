// The window: the hosts this machine is connected to on the left; the
// map of their routes and, under it, the selected route's hops.
#pragma once

#include "Engine.h"

#include <QMainWindow>

class HopModel;
class HostModel;
class MapView;
class Sound;
class QLabel;
class QNetworkAccessManager;
class QSortFilterProxyModel;
class QSplitter;
class QToolButton;
class QTreeView;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  MainWindow(Engine *engine, GeoIp *geo, QWidget *parent = nullptr);

  // Select the host furthest away (pictures of the window).
  void selectFarthest();

protected:
  void closeEvent(QCloseEvent *) override;
  void changeEvent(QEvent *) override;

private:
  void refresh();
  void selectHost(const QString &ip);
  void onEvent(Engine::Event what, const QString &ip, int n);
  void fetchGeoIp();
  void say(const QString &text);

  Engine *m_engine;
  GeoIp *m_geo;
  HostModel *m_hosts;
  HopModel *m_hops;
  QSortFilterProxyModel *m_hostSort;
  QTreeView *m_hostView, *m_hopView;
  MapView *m_map;
  QSplitter *m_hsplit, *m_vsplit;
  QLabel *m_down, *m_up, *m_connCount, *m_hostCount, *m_status;
  QToolButton *m_pause, *m_auto, *m_names, *m_soundButton, *m_geoButton;
  Sound *m_sound;
  QNetworkAccessManager *m_net = nullptr;
  bool m_fetching = false, m_refreshing = false;
  QString m_said;
};
