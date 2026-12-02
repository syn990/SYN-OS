// Where an address is: country, city and a point on the map, from a
// MaxMind-format database (.mmdb) read with libmaxminddb.
//
// A city database (GeoLite2-City, DB-IP City Lite) gives the point
// itself. A country database gives the country only, and the point is
// then the middle of that country (World.h). The first database found is
// used, a city one before a country one:
//   $SYN_TORRENT_GEOIP
//   <data dir>/*.mmdb             (where "Fetch GeoIP database" puts it)
//   /usr/share/GeoIP, /var/lib/GeoIP
//   qBittorrent's own copy, when it has one
#pragma once

#include <QHash>
#include <QString>

struct GeoHit {
  bool ok = false;
  bool exact = false;   // the point is the database's, not the country's middle
  QString cc, country, city;
  double lat = 0, lon = 0;

  QString place() const;   // "Berlin, Germany" / "Germany"
  QString key() const;     // peers with the same key are one node on the map
};

class GeoIp {
public:
  explicit GeoIp(const QString &dataDir);
  ~GeoIp();
  GeoIp(const GeoIp &) = delete;
  GeoIp &operator=(const GeoIp &) = delete;

  // Look for a database again (after one has been fetched).
  void reload();
  bool available() const { return m_db != nullptr; }
  QString databasePath() const { return m_path; }
  GeoHit lookup(const QString &ip);

private:
  void close();
  QString m_dataDir, m_path;
  struct MMDB_s *m_db = nullptr;
  QHash<QString, GeoHit> m_cache;
};
