// The two tables: the hosts this machine is connected to, and the hops
// of the route to the selected one.
#pragma once

#include "Engine.h"

#include <QAbstractTableModel>

enum { SortRole = Qt::UserRole + 1 };   // what a column sorts by

class HostModel : public QAbstractTableModel {
  Q_OBJECT
public:
  enum Col { Proc, Host, Where, Hops, Rtt, Down, Up, Total, ColCount };
  explicit HostModel(Engine *engine, QObject *parent = nullptr);

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  int columnCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index, int role) const override;
  QVariant headerData(int section, Qt::Orientation o, int role) const override;

  QString ipAt(int row) const;
  int rowOf(const QString &ip) const;
  // Take the engine's list as it is now.
  void refresh();

private:
  Engine *m_engine;
  QList<HostRow> m_rows;
};

class HopModel : public QAbstractTableModel {
  Q_OBJECT
public:
  enum Col { Ttl, Ip, Name, Where, Net, Loss, Last, Avg, Best, ColCount };
  explicit HopModel(QObject *parent = nullptr);

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  int columnCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index, int role) const override;
  QVariant headerData(int section, Qt::Orientation o, int role) const override;

  void setHops(const QList<Hop> &hops);

private:
  QList<Hop> m_hops;
};
