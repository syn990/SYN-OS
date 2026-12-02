#include "Sound.h"

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

#include <cmath>
#include <cstdint>
#include <vector>

namespace {
const int kRate = 44100;
const int kHops = 30;
const int kGapMs = 70;     // between one queued sound and the next
const int kQueueMax = 40;

// One note: a sine and a little of its octave, gliding from one pitch to
// another, struck and left to die away.
void note(std::vector<float> &out, double from, double to, double ms, double level) {
  const int n = int(kRate * ms / 1000.0);
  double phase = 0;
  for (int i = 0; i < n; ++i) {
    const double t = double(i) / n;
    phase += 2 * M_PI * (from + (to - from) * t) / kRate;
    const double attack = qMin(1.0, i / (kRate * 0.004));
    const double env = attack * std::exp(-4.5 * t);
    out.push_back(float(level * env * (std::sin(phase) + 0.25 * std::sin(2 * phase))));
  }
}

bool writeWav(const QString &path, const std::vector<float> &samples, double volume) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return false;
  const quint32 bytes = quint32(samples.size() * 2);
  QByteArray h;
  auto u32 = [&](quint32 v) { h.append(reinterpret_cast<const char *>(&v), 4); };
  auto u16 = [&](quint16 v) { h.append(reinterpret_cast<const char *>(&v), 2); };
  h.append("RIFF");
  u32(36 + bytes);
  h.append("WAVEfmt ");
  u32(16);
  u16(1);            // PCM
  u16(1);            // mono
  u32(kRate);
  u32(kRate * 2);
  u16(2);
  u16(16);
  h.append("data");
  u32(bytes);
  f.write(h);
  QByteArray pcm;
  pcm.reserve(int(bytes));
  for (float s : samples) {
    const qint16 v = qint16(qBound(-1.0, double(s) * volume, 1.0) * 32767);
    pcm.append(reinterpret_cast<const char *>(&v), 2);
  }
  return f.write(pcm) == pcm.size();
}
}  // namespace

Sound::Sound(QObject *parent) : QObject(parent) {
#ifdef Q_OS_WIN
  m_player = QStringLiteral("PlaySound");   // Windows' own; always there
#else
  for (const char *name : {"pw-play", "paplay", "aplay"}) {
    m_player = QStandardPaths::findExecutable(QLatin1String(name));
    if (!m_player.isEmpty()) break;
  }
#endif
  if (!m_dir.isValid()) m_player.clear();
  if (m_player.isEmpty()) return;

  // How loud: volume=0..100 in the settings file; 50 unless it says.
  const double volume = qBound(0, QSettings().value(QStringLiteral("volume"), 50).toInt(), 100) / 100.0;
  auto make = [&](Kind kind, int step, const std::vector<float> &s) { writeWav(file(kind, step), s, volume); };
  std::vector<float> s;
  // A semitone a hop, from E4: thirty hops is two and a half octaves.
  for (int hop = 1; hop <= kHops; ++hop) {
    s.clear();
    const double f = 329.63 * std::pow(2.0, (hop - 1) / 12.0);
    note(s, f, f, 70, 0.45);
    make(Hop, hop, s);
  }
  s.clear();
  note(s, 880, 880, 90, 0.5);
  note(s, 1318.5, 1318.5, 220, 0.5);
  make(Reached, 0, s);
  s.clear();
  note(s, 1318.5, 1318.5, 45, 0.18);
  make(ReachedOther, 0, s);
  s.clear();
  note(s, 196, 185, 220, 0.55);
  make(Unreached, 0, s);
  s.clear();
  note(s, 150, 110, 90, 0.6);
  make(Lost, 0, s);
  s.clear();
  note(s, 660, 660, 40, 0.25);
  make(Appeared, 0, s);
  s.clear();
  note(s, 440, 330, 70, 0.18);
  make(Left, 0, s);

  m_timer.setInterval(kGapMs);
  connect(&m_timer, &QTimer::timeout, this, &Sound::next);
}

QString Sound::file(Kind kind, int step) const {
  return m_dir.filePath(QStringLiteral("%1-%2.wav").arg(int(kind)).arg(step));
}

void Sound::setOn(bool on) {
  m_on = on;
  if (!on) {
    m_queue.clear();
    m_timer.stop();
  }
}

void Sound::play(Kind kind, int step) {
  if (!m_on || m_player.isEmpty()) return;
  if (kind == Hop) step = qBound(1, step, kHops);
  else {
    step = 0;
    // Forty hosts appearing at once are one blip, not forty: anything
    // but a hop is heard once per quarter second, and once in the queue.
    if (m_last[kind].isValid() && m_last[kind].elapsed() < 250) return;
    for (const Item &i : std::as_const(m_queue))
      if (i.kind == kind) return;
  }
  if (m_queue.size() >= kQueueMax) return;
  m_queue.append({kind, step});
  if (!m_timer.isActive()) {
    next();
    m_timer.start();
  }
}

void Sound::next() {
  if (m_queue.isEmpty()) {
    m_timer.stop();
    return;
  }
  const Item i = m_queue.takeFirst();
  m_last[i.kind].start();
#ifdef Q_OS_WIN
  // PlaySound plays one sound at a time, a new one cutting the last
  // short: the next waits until this one is over.
  const QString path = file(i.kind, i.step);
  PlaySoundW(reinterpret_cast<const wchar_t *>(path.utf16()), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
  const qint64 ms = (QFileInfo(path).size() - 44) * 1000 / (kRate * 2);
  m_timer.setInterval(int(qMax<qint64>(kGapMs, ms)));
#else
  QStringList args;
  if (m_player.endsWith(QLatin1String("/aplay"))) args << QStringLiteral("-q");
  QProcess::startDetached(m_player, args << file(i.kind, i.step));
#endif
}
