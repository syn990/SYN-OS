#include "World.h"

#include <QFile>

const World &World::get() {
  static const World w;
  return w;
}

const Country *World::country(const QString &cc) const {
  auto it = m_countries.constFind(cc);
  return it == m_countries.constEnd() ? nullptr : &it.value();
}

World::World() {
  QFile f(QStringLiteral(":/world.txt"));
  if (!f.open(QIODevice::ReadOnly)) return;
  while (!f.atEnd()) {
    const QString line = QString::fromUtf8(f.readLine()).trimmed();
    if (line.startsWith(QLatin1String("C "))) {
      Country c;
      c.cc = line.section(QLatin1Char(' '), 1, 1);
      c.lat = line.section(QLatin1Char(' '), 2, 2).toDouble();
      c.lon = line.section(QLatin1Char(' '), 3, 3).toDouble();
      c.name = line.section(QLatin1Char(' '), 4);
      m_countries.insert(c.cc, c);
    } else if (line.startsWith(QLatin1String("P "))) {
      QPolygonF ring;
      const auto points = QStringView(line).mid(2).split(QLatin1Char(' '), Qt::SkipEmptyParts);
      for (const QStringView p : points) {
        const qsizetype comma = p.indexOf(QLatin1Char(','));
        ring << QPointF(p.left(comma).toDouble(), p.mid(comma + 1).toDouble());
      }
      m_land << ring;
    }
  }
}
