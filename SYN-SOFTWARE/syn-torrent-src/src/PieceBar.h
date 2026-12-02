// The download bar of the selected torrent, piece by piece: each column
// of pixels is as bright as the share of its pieces that are had, so
// what's missing shows as gaps where it is in the file.
#pragma once

#include "Engine.h"

#include <QWidget>

class PieceBar : public QWidget {
  Q_OBJECT
public:
  explicit PieceBar(QWidget *parent = nullptr);
  // nullptr: nothing selected.
  void setTorrent(const TorrentRow *row);
  QSize sizeHint() const override;

protected:
  void paintEvent(QPaintEvent *) override;

private:
  bool m_has = false;
  TorrentRow m_row;
};
