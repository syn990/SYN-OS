// The BitTorrent side: one libtorrent session, and what the window shows
// of it, refreshed once a second.
//
// What it keeps, under the data dir (~/.local/share/syn-torrent):
//   session.state            the DHT's routing table and the settings
//   resume/<hash>.fastresume one per torrent: what it is, where it saves,
//                            which pieces are had. Written when a torrent
//                            is added, every minute after, and on leaving,
//                            so the list is the same next time.
#pragma once

#include "GeoIp.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <libtorrent/torrent_handle.hpp>

#include <memory>
#include <vector>

namespace libtorrent { class session; struct alert; }

struct TorrentRow {
  enum State { Checking, Metadata, Downloading, Finished, Seeding, Paused, Queued, Error };

  libtorrent::torrent_handle handle;
  QString id;          // the info-hash, hex
  QString name, savePath, error;
  State state = Checking;
  qint64 size = 0, done = 0, uploaded = 0;
  double progress = 0;   // 0..1
  int down = 0, up = 0;  // bytes a second
  int peers = 0, seeds = 0;
  qint64 eta = -1;       // seconds, -1 unknown
  std::vector<bool> pieces;

  QString stateText() const;
  bool paused() const { return state == Paused; }
};

struct PeerRow {
  QString torrentId, ip, client, flags;
  int port = 0;
  double progress = 0;
  int down = 0, up = 0;
  qint64 totalDown = 0, totalUp = 0;
  GeoHit geo;
};

class Engine : public QObject {
  Q_OBJECT
public:
  Engine(const QString &dataDir, GeoIp *geo, QObject *parent = nullptr);
  ~Engine() override;

  // A magnet link, or the path of a .torrent file. False, with why, when
  // it can't be read; a torrent already in the list comes back through
  // message().
  bool add(const QString &magnetOrFile, const QString &saveDir, QString *why);
  void pause(const QString &id);
  void resume(const QString &id);
  void remove(const QString &id, bool deleteFiles);

  const QList<TorrentRow> &torrents() const { return m_rows; }
  const TorrentRow *torrent(const QString &id) const;
  // The peers of one torrent, or of all of them for an empty id.
  QList<PeerRow> peers(const QString &id) const;

  int downRate() const { return m_down; }
  int upRate() const { return m_up; }
  int dhtNodes() const { return m_dhtNodes; }
  int listenPort() const;
  // This machine as the swarm sees it; empty until a peer or tracker says.
  QString externalIp() const { return m_externalIp; }

  // Write everything down and stop. Called once, on leaving. False if
  // the session is still closing its connections after a few seconds
  // (trackers that don't answer the goodbye): everything is on disk by
  // then, and the caller should leave without waiting for it (_exit).
  bool shutdown();

signals:
  void updated();
  void listChanged();
  void message(const QString &text);

private:
  void tick();
  void handleAlerts();
  void handleAlert(libtorrent::alert *a);
  void refreshPeers();
  int rowOf(const libtorrent::torrent_handle &h) const;
  QString resumeFile(const QString &id) const;
  void writeResume(const QString &id, const std::vector<char> &buf);

  std::unique_ptr<libtorrent::session> m_ses;
  QString m_dataDir;
  GeoIp *m_geo;
  QTimer m_timer;
  QList<TorrentRow> m_rows;
  QHash<QString, QList<PeerRow>> m_peers;
  int m_down = 0, m_up = 0, m_dhtNodes = 0, m_dhtMetric = -1, m_ticks = 0;
  QString m_externalIp;
  bool m_stopped = false, m_clean = true;
};
