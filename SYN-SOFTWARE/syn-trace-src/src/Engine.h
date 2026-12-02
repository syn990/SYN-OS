// What the window shows: every host this machine has a connection to,
// and the route to each.
//
// Once a second the connections are read (Conns.h) and gathered by the
// address at the other end. A host that's new gets its route traced
// (Tracer.h), a few at a time; the selected host's route is probed again
// every second for as long as it's selected. Only hosts this machine is
// already talking to are ever probed: there is nowhere to type one in.
#pragma once

#include "Conns.h"
#include "GeoIp.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

class Trace;
struct ProbeResult;

struct Hop {
  int ttl = 0;
  QString ip, name;   // empty until it answers
  GeoHit geo;
  QString net;        // "AS1234 Somebody"
  // The database puts it further away than its answers could have come
  // from in the time they took: it isn't drawn there.
  bool doubt = false;
  bool local = false;        // a private address: nowhere in the world
  bool dest = false;         // it's the host itself
  bool unreachable = false;  // it said it can't deliver
  int sent = 0, recv = 0;
  double last = -1, best = -1, worst = -1, sum = 0;

  bool placed() const { return geo.ok && !doubt; }
  double avg() const { return recv ? sum / recv : -1; }
  int loss() const { return sent ? 100 * (sent - recv) / sent : 0; }
};

struct HostRow {
  enum State { Waiting, Tracing, Reached, Unreached, Off };

  QString ip, name;
  QStringList procs, ports;   // "tcp/443"
  bool local = false;         // a private address: nowhere in the world
  GeoHit geo;
  QString net;
  bool doubt = false;         // as Hop::doubt
  int conns = 0;
  qint64 total = 0;           // bytes both ways, while it was watched
  int rateIn = 0, rateOut = 0;
  qint64 firstSeen = 0, lastSeen = 0;
  bool live = false;          // has a connection now
  State state = Waiting;
  QList<Hop> hops;
  int rounds = 0, misses = 0;
  bool everReached = false, udp = false;

  bool placed() const { return geo.ok && !doubt; }
  // The name when there is one, the address when not.
  QString label() const;
  // The host's own answer time; < 0 when it doesn't answer.
  double rtt() const { return !hops.isEmpty() && hops.last().dest ? hops.last().avg() : -1; }
};

class Engine : public QObject {
  Q_OBJECT
public:
  explicit Engine(GeoIp *geo, QObject *parent = nullptr);
  ~Engine() override;

  const QList<HostRow> &hosts() const { return m_hosts; }
  const HostRow *host(const QString &ip) const;

  // The host whose route is probed every second; empty for none.
  void select(const QString &ip);
  QString selected() const { return m_selected; }
  // Forget the selected host's route and trace it again.
  void retrace();

  // Trace each new host's route by itself. Off: only the selected one's.
  void setAutoTrace(bool on);
  bool autoTrace() const { return m_auto; }
  // Ask the system's DNS for the name of each address.
  void setNames(bool on);
  bool names() const { return m_names; }
  // Stop reading connections and sending probes.
  void setPaused(bool on);
  bool paused() const { return m_paused; }

  // Where this machine is; !ok when that can't be worked out.
  GeoHit home() const { return m_home; }
  // A database was fetched: place everything again.
  void geoChanged();

  int downRate() const { return m_down; }
  int upRate() const { return m_up; }
  int connCount() const { return m_connCount; }
  int tracing() const { return int(m_traces.size()); }

  void shutdown();

  // Things that happen, for whoever wants to say so (Sound.h).
  enum Event {
    HostAppeared,    // a host this machine wasn't connected to
    HostLeft,        // one it no longer is, gone from the list
    HopFound,        // n: a hop of ip's route answered for the first time
    RouteReached,    // n: ip itself answered for the first time, n hops out
    RouteUnreached,  // ip's route is traced and ip doesn't answer
    ProbeLost,       // ip, which does answer, didn't this time
  };

signals:
  void updated();
  void event(Engine::Event what, const QString &ip, int n);

private:
  void tick();
  void pump();
  void startTrace(HostRow &h);
  void onRound(const QString &ip, const QList<ProbeResult> &results, bool udp);
  void onTraceDone(Trace *t);
  HostRow *find(const QString &ip);
  void reindex();
  void lookupName(const QString &ip);
  void findHome();
  void judge(HostRow &h);

  GeoIp *m_geo;
  Conns m_conns;
  QList<HostRow> m_hosts;
  QHash<QString, int> m_index;
  QHash<quint64, QPair<qint64, qint64>> m_prev;   // a connection's bytes at the last tick
  QHash<QString, Trace *> m_traces;
  QHash<QString, QString> m_nameOf;
  QSet<QString> m_asked, m_own;
  QString m_selected;
  GeoHit m_home;
  bool m_homeFixed = false;
  bool m_auto = true, m_names = true, m_paused = false;
  int m_down = 0, m_up = 0, m_connCount = 0, m_ticks = 0;
  qint64 m_lastTick = 0;
  QTimer m_timer;
};
