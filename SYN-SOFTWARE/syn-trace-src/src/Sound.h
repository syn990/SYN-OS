// What's happening, heard: a blip when a host appears, a tick per hop as
// the selected route is found (higher the further out), two notes when it
// reaches the host, a low one when the host doesn't answer or a hop
// drops a probe.
//
// The sounds are short tones made here and written once as .wav files to
// a temporary folder; each is played by PipeWire's pw-play (paplay or
// aplay where that isn't there), on Windows by its own PlaySound. Events
// that come together are played one after another, so a route found in
// one go is still heard hop by hop.
#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QList>
#include <QTemporaryDir>
#include <QTimer>

class Sound : public QObject {
  Q_OBJECT
public:
  enum Kind { Appeared, Left, Hop, Reached, ReachedOther, Unreached, Lost, KindCount };

  explicit Sound(QObject *parent = nullptr);

  // There is a player to play them with.
  bool available() const { return !m_player.isEmpty(); }
  void setOn(bool on);
  bool on() const { return m_on; }
  // step: for Hop, which hop (1..30).
  void play(Kind kind, int step = 0);

private:
  void next();
  QString file(Kind kind, int step) const;

  struct Item { Kind kind; int step; };
  QString m_player;
  QTemporaryDir m_dir;
  QList<Item> m_queue;
  QTimer m_timer;
  QElapsedTimer m_last[KindCount];
  bool m_on = true;
};
