// The map: coastlines, and a point and a name per country. From
// resources/world.txt (Natural Earth; tools/make-world.py makes it).
#pragma once

#include <QHash>
#include <QList>
#include <QPolygonF>
#include <QString>

struct Country {
  QString cc, name;
  double lat = 0, lon = 0;
};

class World {
public:
  static const World &get();
  const Country *country(const QString &cc) const;
  // Rings of (longitude, latitude).
  const QList<QPolygonF> &land() const { return m_land; }

private:
  World();
  QHash<QString, Country> m_countries;
  QList<QPolygonF> m_land;
};
