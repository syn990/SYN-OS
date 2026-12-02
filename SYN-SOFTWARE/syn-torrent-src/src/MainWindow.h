// The window: the torrents on top, under them the selected one's piece
// bar, the peer map and the peer table.
#pragma once

#include "Engine.h"

#include <QMainWindow>

class GeoIp;
class MapView;
class PeerModel;
class PieceBar;
class TorrentModel;
class QLabel;
class QNetworkAccessManager;
class QSortFilterProxyModel;
class QSplitter;
class QToolButton;
class QTreeView;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  MainWindow(Engine *engine, GeoIp *geo, const QString &dataDir, QWidget *parent = nullptr);

  // A magnet link or a .torrent path, from the command line, another
  // instance, a drop or a paste. With ask, the add dialog opens on it.
  void addLink(const QString &link, bool ask);
  void setSavePath(const QString &dir);

protected:
  void closeEvent(QCloseEvent *) override;
  void changeEvent(QEvent *) override;
  void dragEnterEvent(QDragEnterEvent *) override;
  void dropEvent(QDropEvent *) override;

private:
  void refresh();
  void relist();
  void selectionChanged();
  QStringList selectedIds() const;
  void showAddDialog(const QString &prefill);
  void pauseSelected();
  void resumeSelected();
  void removeSelected();
  void openFolder();
  void paste();
  void fetchGeoIp();
  void say(const QString &text);
  QString savePath() const;

  Engine *m_engine;
  GeoIp *m_geo;
  QString m_dataDir, m_selected, m_homeIp;
  TorrentModel *m_torrents;
  PeerModel *m_peers;
  QSortFilterProxyModel *m_peerSort;
  QTreeView *m_torrentView, *m_peerView;
  PieceBar *m_pieceBar;
  MapView *m_map;
  QSplitter *m_vsplit, *m_hsplit;
  QLabel *m_down, *m_up, *m_peerCount, *m_dht, *m_status;
  QToolButton *m_geoButton;
  QNetworkAccessManager *m_net = nullptr;
  bool m_fetching = false;
};
