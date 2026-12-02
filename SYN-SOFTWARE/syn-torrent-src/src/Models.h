// The two tables (torrents, peers) and the bar both draw progress with.
#pragma once

#include "Engine.h"

#include <QAbstractTableModel>
#include <QStyledItemDelegate>

// What the bar delegate asks a cell for.
enum BarRole {
  BarFraction = Qt::UserRole + 1,   // double 0..1
  BarKind,                          // BarLook
  SortRole,                         // what the column sorts by
};
enum BarLook { BarActive, BarDone, BarIdle, BarError };

class TorrentModel : public QAbstractTableModel {
  Q_OBJECT
public:
  enum Col { Name, Progress, Size, Down, Up, Peers, Eta, Status, ColCount };
  explicit TorrentModel(Engine *engine, QObject *parent = nullptr);

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  int columnCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index, int role) const override;
  QVariant headerData(int section, Qt::Orientation o, int role) const override;

  QString idAt(int row) const;
  int rowOf(const QString &id) const;
  // The engine's list has new numbers / a different length.
  void refresh();
  void relist();

private:
  Engine *m_engine;
};

class PeerModel : public QAbstractTableModel {
  Q_OBJECT
public:
  enum Col { Cc, Place, Ip, Client, Flags, Progress, Down, Up, Got, Sent, ColCount };
  explicit PeerModel(QObject *parent = nullptr);

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  int columnCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index, int role) const override;
  QVariant headerData(int section, Qt::Orientation o, int role) const override;

  void setPeers(const QList<PeerRow> &peers);
  const PeerRow *peerAt(int row) const;

private:
  QList<PeerRow> m_peers;
};

// A progress bar in a table cell: blocks in the accent, the percentage
// over them.
class BarDelegate : public QStyledItemDelegate {
  Q_OBJECT
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override;
  // The same bar, anywhere.
  static void drawBar(QPainter *p, const QRect &r, double fraction, BarLook look, const QPalette &pal,
                      const QString &label);
};
