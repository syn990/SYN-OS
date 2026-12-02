// Where an address is and whose network it's on, from MaxMind-format
// databases (.mmdb) read on this machine with libmaxminddb. No address
// is sent anywhere to be looked up.
//
// Two databases, each optional:
//   - where: a city one (GeoLite2-City, DB-IP City Lite) gives the point
//     itself; a country one gives the country, and the point is then
//     the middle of it (World.h);
//   - whose: an ASN one (GeoLite2-ASN, DB-IP ASN Lite) gives the
//     network's number and name. It is the file with "asn" in its name.
// The first found of each is used:
//   $SYN_TRACE_GEOIP, $SYN_TRACE_ASN
//   <data dir>/*.mmdb             (where the GEOIP button puts them)
//   SYN-TORRENT's, when it has fetched one
//   /usr/share/GeoIP, /var/lib/GeoIP
#pragma once

#include <QHash>
#include <QString>

struct GeoHit {
  bool ok = false;
  bool exact = false;   // the point is the database's, not the country's middle
  QString cc, country, city;
  double lat = 0, lon = 0;

  QString place() const;   // "Berlin, Germany" / "Germany"
};

// Kilometres between two points on the ground.
double kmBetween(double lat1, double lon1, double lat2, double lon2);

class GeoIp {
public:
  explicit GeoIp(const QString &dataDir);
  ~GeoIp();
  GeoIp(const GeoIp &) = delete;
  GeoIp &operator=(const GeoIp &) = delete;

  // Look for the databases again (after one has been fetched).
  void reload();
  bool available() const { return m_db != nullptr; }
  bool hasNetworks() const { return m_asn != nullptr; }
  QString databasePath() const { return m_path; }
  QString dataDir() const { return m_dataDir; }
  GeoHit lookup(const QString &ip);
  // "AS13335 Cloudflare"; empty when it isn't known.
  QString network(const QString &ip);

private:
  void close();
  QString m_dataDir, m_path;
  struct MMDB_s *m_db = nullptr, *m_asn = nullptr;
  QHash<QString, GeoHit> m_cache;
  QHash<QString, QString> m_netCache;
};
