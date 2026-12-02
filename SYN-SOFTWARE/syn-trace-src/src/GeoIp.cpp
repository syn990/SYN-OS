#include "GeoIp.h"

#include "World.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <maxminddb.h>

#include <cmath>

QString GeoHit::place() const {
  if (!ok) return QString();
  return city.isEmpty() ? country : city + QStringLiteral(", ") + country;
}

double kmBetween(double lat1, double lon1, double lat2, double lon2) {
  const double rad = M_PI / 180.0;
  const double a = std::pow(std::sin((lat2 - lat1) * rad / 2), 2) +
                   std::cos(lat1 * rad) * std::cos(lat2 * rad) * std::pow(std::sin((lon2 - lon1) * rad / 2), 2);
  return 2 * 6371.0 * std::asin(std::sqrt(qMin(1.0, a)));
}

GeoIp::GeoIp(const QString &dataDir) : m_dataDir(dataDir) { reload(); }

GeoIp::~GeoIp() { close(); }

void GeoIp::close() {
  for (MMDB_s **db : {&m_db, &m_asn}) {
    if (!*db) continue;
    MMDB_close(*db);
    delete *db;
    *db = nullptr;
  }
  m_path.clear();
  m_cache.clear();
  m_netCache.clear();
}

namespace {
MMDB_s *openFirst(const QStringList &candidates, QString *path) {
  for (const QString &file : candidates) {
    auto *db = new MMDB_s;
    if (MMDB_open(QFile::encodeName(file).constData(), MMDB_MODE_MMAP, db) == MMDB_SUCCESS) {
      if (path) *path = file;
      return db;
    }
    delete db;
  }
  return nullptr;
}
}  // namespace

void GeoIp::reload() {
  close();
  QStringList where, whose;
  const QString env = qEnvironmentVariable("SYN_TRACE_GEOIP"), envAsn = qEnvironmentVariable("SYN_TRACE_ASN");
  if (!env.isEmpty()) where << env;
  if (!envAsn.isEmpty()) whose << envAsn;
  const QString share = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  const QStringList dirs = {m_dataDir, share + QStringLiteral("/syn-torrent"), QStringLiteral("/usr/share/GeoIP"),
                            QStringLiteral("/var/lib/GeoIP")};
  for (const QString &dir : dirs) {
    QStringList city, other;
    const auto files = QDir(dir).entryInfoList({QStringLiteral("*.mmdb")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo &fi : files) {
      const QString name = fi.fileName();
      if (name.contains(QLatin1String("asn"), Qt::CaseInsensitive)) whose << fi.absoluteFilePath();
      else (name.contains(QLatin1String("city"), Qt::CaseInsensitive) ? city : other) << fi.absoluteFilePath();
    }
    where << city << other;
  }
  m_db = openFirst(where, &m_path);
  m_asn = openFirst(whose, nullptr);
}

namespace {
QString text(MMDB_entry_s *entry, const char *const *path) {
  MMDB_entry_data_s d;
  if (MMDB_aget_value(entry, &d, path) != MMDB_SUCCESS || !d.has_data || d.type != MMDB_DATA_TYPE_UTF8_STRING)
    return QString();
  return QString::fromUtf8(d.utf8_string, int(d.data_size));
}

bool number(MMDB_entry_s *entry, const char *const *path, double *out) {
  MMDB_entry_data_s d;
  if (MMDB_aget_value(entry, &d, path) != MMDB_SUCCESS || !d.has_data) return false;
  if (d.type == MMDB_DATA_TYPE_DOUBLE) *out = d.double_value;
  else if (d.type == MMDB_DATA_TYPE_FLOAT) *out = d.float_value;
  else if (d.type == MMDB_DATA_TYPE_UINT32) *out = d.uint32;
  else if (d.type == MMDB_DATA_TYPE_UINT16) *out = d.uint16;
  else return false;
  return true;
}
}  // namespace

GeoHit GeoIp::lookup(const QString &ip) {
  if (!m_db) return GeoHit();
  auto cached = m_cache.constFind(ip);
  if (cached != m_cache.constEnd()) return cached.value();

  GeoHit hit;
  int gai = 0, err = 0;
  MMDB_lookup_result_s r = MMDB_lookup_string(m_db, ip.toLatin1().constData(), &gai, &err);
  if (gai == 0 && err == MMDB_SUCCESS && r.found_entry) {
    static const char *const kCc[] = {"country", "iso_code", nullptr};
    static const char *const kCountry[] = {"country", "names", "en", nullptr};
    static const char *const kCity[] = {"city", "names", "en", nullptr};
    static const char *const kLat[] = {"location", "latitude", nullptr};
    static const char *const kLon[] = {"location", "longitude", nullptr};
    hit.cc = text(&r.entry, kCc).toUpper();
    hit.country = text(&r.entry, kCountry);
    hit.city = text(&r.entry, kCity);
    hit.exact = number(&r.entry, kLat, &hit.lat) && number(&r.entry, kLon, &hit.lon);
    const Country *c = World::get().country(hit.cc);
    if (hit.country.isEmpty()) hit.country = c ? c->name : hit.cc;
    if (!hit.exact && c) {
      hit.lat = c->lat;
      hit.lon = c->lon;
    }
    hit.ok = !hit.cc.isEmpty() && (hit.exact || c);
  }
  if (m_cache.size() > 20000) m_cache.clear();
  m_cache.insert(ip, hit);
  return hit;
}

QString GeoIp::network(const QString &ip) {
  if (!m_asn) return QString();
  auto cached = m_netCache.constFind(ip);
  if (cached != m_netCache.constEnd()) return cached.value();

  QString net;
  int gai = 0, err = 0;
  MMDB_lookup_result_s r = MMDB_lookup_string(m_asn, ip.toLatin1().constData(), &gai, &err);
  if (gai == 0 && err == MMDB_SUCCESS && r.found_entry) {
    static const char *const kNumber[] = {"autonomous_system_number", nullptr};
    static const char *const kName[] = {"autonomous_system_organization", nullptr};
    double as = 0;
    if (number(&r.entry, kNumber, &as)) net = QStringLiteral("AS%1 %2").arg(qint64(as)).arg(text(&r.entry, kName)).trimmed();
  }
  if (m_netCache.size() > 20000) m_netCache.clear();
  m_netCache.insert(ip, net);
  return net;
}
