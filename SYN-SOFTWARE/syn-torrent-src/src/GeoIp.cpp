#include "GeoIp.h"

#include "World.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <maxminddb.h>

QString GeoHit::place() const {
  if (!ok) return QString();
  return city.isEmpty() ? country : city + QStringLiteral(", ") + country;
}

QString GeoHit::key() const {
  return QStringLiteral("%1:%2:%3").arg(cc).arg(qRound(lat)).arg(qRound(lon));
}

GeoIp::GeoIp(const QString &dataDir) : m_dataDir(dataDir) { reload(); }

GeoIp::~GeoIp() { close(); }

void GeoIp::close() {
  if (m_db) {
    MMDB_close(m_db);
    delete m_db;
    m_db = nullptr;
  }
  m_path.clear();
  m_cache.clear();
}

void GeoIp::reload() {
  close();
  QStringList candidates;
  const QString env = qEnvironmentVariable("SYN_TORRENT_GEOIP");
  if (!env.isEmpty()) candidates << env;
  const QStringList dirs = {
      m_dataDir, QStringLiteral("/usr/share/GeoIP"), QStringLiteral("/var/lib/GeoIP"),
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/qBittorrent/GeoDB")};
  for (const QString &dir : dirs) {
    QStringList city, other;
    const auto files = QDir(dir).entryInfoList({QStringLiteral("*.mmdb")}, QDir::Files, QDir::Name);
    for (const QFileInfo &fi : files)
      (fi.fileName().contains(QLatin1String("city"), Qt::CaseInsensitive) ? city : other) << fi.absoluteFilePath();
    candidates << city << other;
  }
  for (const QString &path : candidates) {
    auto *db = new MMDB_s;
    if (MMDB_open(QFile::encodeName(path).constData(), MMDB_MODE_MMAP, db) == MMDB_SUCCESS) {
      m_db = db;
      m_path = path;
      return;
    }
    delete db;
  }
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
