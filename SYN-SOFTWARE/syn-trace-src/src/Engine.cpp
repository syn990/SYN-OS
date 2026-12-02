#include "Engine.h"

#include "Syn.h"
#include "Tracer.h"

#include <QDateTime>
#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkInterface>
#include <QSettings>

namespace {
const int kAtOnce = 3;          // routes traced at the same time, the selected one aside
const int kRounds = 3;          // probes per hop for a host that isn't selected
const qint64 kKeepMs = 60000;   // a host stays listed this long after its last connection

// 100.64.0.0/10: carrier NAT, and Tailscale. Private in all but name.
bool sharedSpace(const QHostAddress &a) {
  return a.protocol() == QAbstractSocket::IPv4Protocol && a.isInSubnet(QHostAddress(QStringLiteral("100.64.0.0")), 10);
}

bool isLocal(const QString &ip) {
  const QHostAddress a(ip);
  return a.isPrivateUse() || a.isLinkLocal() || a.isLoopback() || sharedSpace(a);
}
}  // namespace

QString HostRow::label() const {
  const QString shown = showName(name);
  return shown.isEmpty() ? showAddr(ip) : shown;
}

Engine::Engine(GeoIp *geo, QObject *parent) : QObject(parent), m_geo(geo) {
  qRegisterMetaType<QList<ProbeResult>>();
  findHome();
  connect(&m_timer, &QTimer::timeout, this, &Engine::tick);
  m_timer.start(1000);
  tick();
}

Engine::~Engine() { shutdown(); }

void Engine::shutdown() {
  m_timer.stop();
  const auto traces = m_traces.values();
  m_traces.clear();
  for (Trace *t : traces) {
    t->disconnect(this);
    t->stop();
  }
  for (Trace *t : traces) {
    t->wait(1000);
    delete t;
  }
}

const HostRow *Engine::host(const QString &ip) const {
  auto it = m_index.constFind(ip);
  return it == m_index.constEnd() ? nullptr : &m_hosts[it.value()];
}

HostRow *Engine::find(const QString &ip) {
  auto it = m_index.constFind(ip);
  return it == m_index.constEnd() ? nullptr : &m_hosts[it.value()];
}

void Engine::reindex() {
  m_index.clear();
  for (int i = 0; i < m_hosts.size(); ++i) m_index.insert(m_hosts[i].ip, i);
}

// Where this machine is, the best that can be said without asking
// anybody: what the user set (home=LAT,LON in the settings file); the
// place of a public address this machine itself has (IPv6 mostly);
// failing those, the nearest router with a public address, once a route
// has one.
void Engine::findHome() {
  m_homeFixed = false;
  m_home = GeoHit();
  const QStringList set = QSettings().value(QStringLiteral("home")).toString().split(QLatin1Char(','));
  if (set.size() == 2) {
    bool okLat = false, okLon = false;
    const double lat = set[0].toDouble(&okLat), lon = set[1].toDouble(&okLon);
    if (okLat && okLon) {
      m_home.ok = m_home.exact = true;
      m_home.lat = lat;
      m_home.lon = lon;
      m_homeFixed = true;
      return;
    }
  }
  m_own.clear();
  const auto addresses = QNetworkInterface::allAddresses();
  for (const QHostAddress &a : addresses) {
    QHostAddress plain = a;
    plain.setScopeId(QString());
    m_own.insert(plain.toString());
  }
  for (const QString &ip : std::as_const(m_own)) {
    if (isLocal(ip)) continue;
    const GeoHit hit = m_geo->lookup(ip);
    if (hit.ok) {
      m_home = hit;
      m_homeFixed = true;
      return;
    }
  }
  int nearest = 1000;
  for (const HostRow &h : std::as_const(m_hosts))
    for (const Hop &hop : h.hops)
      if (hop.geo.ok && hop.ttl < nearest) {
        nearest = hop.ttl;
        m_home = hop.geo;
      }
}

void Engine::geoChanged() {
  for (HostRow &h : m_hosts) {
    h.geo = h.local ? GeoHit() : m_geo->lookup(h.ip);
    h.net = m_geo->network(h.ip);
    for (Hop &hop : h.hops) {
      if (hop.ip.isEmpty()) continue;
      hop.geo = hop.local ? GeoHit() : m_geo->lookup(hop.ip);
      hop.net = m_geo->network(hop.ip);
    }
  }
  findHome();
  for (HostRow &h : m_hosts) judge(h);
  emit updated();
}

// An answer that came back in t milliseconds went there and back in
// that time, and nothing goes down a fibre faster than about 200 km a
// millisecond: so the hop is within t * 100 km. A database that says
// otherwise (an anycast address, a router filed under its owner's head
// office) is wrong about it.
void Engine::judge(HostRow &h) {
  h.doubt = false;
  for (Hop &hop : h.hops) {
    hop.doubt = false;
    if (!m_home.ok || !hop.geo.ok || hop.best < 0) continue;
    hop.doubt = kmBetween(m_home.lat, m_home.lon, hop.geo.lat, hop.geo.lon) > hop.best * 100.0 + 150.0;
    if (hop.dest) h.doubt = hop.doubt;
  }
}

void Engine::lookupName(const QString &ip) {
  if (!m_names || m_asked.contains(ip)) return;
  m_asked.insert(ip);
  QHostInfo::lookupHost(ip, this, [this, ip](const QHostInfo &info) {
    const QString name = info.hostName();
    if (info.error() != QHostInfo::NoError || name.isEmpty() || name == ip) return;
    m_nameOf.insert(ip, name);
    for (HostRow &h : m_hosts) {
      if (h.ip == ip) h.name = name;
      for (Hop &hop : h.hops)
        if (hop.ip == ip) hop.name = name;
    }
  });
}

void Engine::setNames(bool on) {
  m_names = on;
  if (!on) return;
  for (const HostRow &h : std::as_const(m_hosts)) {
    lookupName(h.ip);
    for (const Hop &hop : h.hops)
      if (!hop.ip.isEmpty()) lookupName(hop.ip);
  }
}

void Engine::setAutoTrace(bool on) {
  m_auto = on;
  for (HostRow &h : m_hosts) {
    if (on && h.state == HostRow::Off) h.state = HostRow::Waiting;
    if (!on && h.state == HostRow::Waiting) h.state = HostRow::Off;
  }
  pump();
  emit updated();
}

void Engine::setPaused(bool on) {
  m_paused = on;
  if (on) {
    for (Trace *t : std::as_const(m_traces)) t->stop();
    for (HostRow &h : m_hosts) h.rateIn = h.rateOut = 0;
    m_down = m_up = 0;
  } else {
    m_prev.clear();
    m_lastTick = 0;
    select(m_selected);
  }
  emit updated();
}

void Engine::select(const QString &ip) {
  if (ip != m_selected)
    if (Trace *old = m_traces.value(m_selected)) old->setContinuous(false);
  m_selected = ip;
  HostRow *h = find(ip);
  if (!h || m_paused) return;
  if (Trace *t = m_traces.value(ip)) t->setContinuous(true);
  else startTrace(*h);
}

void Engine::retrace() {
  HostRow *h = find(m_selected);
  if (!h || m_paused) return;
  h->hops.clear();
  h->rounds = h->misses = 0;
  h->everReached = false;
  h->state = HostRow::Waiting;
  // One that's running finishes its round into the emptied list and
  // carries on; one that isn't is started.
  select(m_selected);
  emit updated();
}

void Engine::startTrace(HostRow &h) {
  if (m_traces.contains(h.ip)) return;
  auto *t = new Trace(h.ip, kRounds, this);
  t->setContinuous(h.ip == m_selected);
  connect(t, &Trace::round, this, &Engine::onRound);
  connect(t, &QThread::finished, this, [this, t] { onTraceDone(t); });
  m_traces.insert(h.ip, t);
  if (h.state == HostRow::Waiting || h.state == HostRow::Off) h.state = HostRow::Tracing;
  t->start();
}

void Engine::onTraceDone(Trace *t) {
  if (m_traces.value(t->ip()) == t) m_traces.remove(t->ip());
  t->deleteLater();
  if (HostRow *h = find(t->ip())) {
    if (h->state == HostRow::Tracing) h->state = h->rounds ? HostRow::Unreached : (m_auto ? HostRow::Waiting : HostRow::Off);
    // Selected while its last round was finishing: carry on.
    if (h->ip == m_selected && !m_paused) startTrace(*h);
  }
  pump();
}

// Start routes that are waiting, the hosts with a connection first.
void Engine::pump() {
  if (m_paused) return;
  int running = 0;
  for (auto it = m_traces.constBegin(); it != m_traces.constEnd(); ++it)
    if (it.key() != m_selected) ++running;
  for (int pass = 0; pass < 2; ++pass)
    for (HostRow &h : m_hosts) {
      if (running >= kAtOnce) return;
      if (h.state != HostRow::Waiting || (pass == 0 && !h.live)) continue;
      startTrace(h);
      ++running;
    }
}

void Engine::onRound(const QString &ip, const QList<ProbeResult> &results, bool udp) {
  HostRow *h = find(ip);
  if (!h) return;
  h->udp = udp;
  ++h->rounds;
  int reachedAt = 0;
  for (const ProbeResult &p : results) {
    while (h->hops.size() < p.ttl) {
      Hop hop;
      hop.ttl = int(h->hops.size()) + 1;
      h->hops << hop;
    }
    Hop &hop = h->hops[p.ttl - 1];
    ++hop.sent;
    hop.last = p.ms;
    if (p.ms < 0) {
      if (hop.dest) emit event(ProbeLost, ip, p.ttl);
      continue;
    }
    if (++hop.recv == 1) emit event(HopFound, ip, p.ttl);
    hop.sum += p.ms;
    hop.best = hop.best < 0 ? p.ms : qMin(hop.best, p.ms);
    hop.worst = qMax(hop.worst, p.ms);
    hop.dest = p.reached;
    hop.unreachable = p.unreachable;
    if (p.reached) reachedAt = p.ttl;
    if (hop.ip != p.from) {
      hop.ip = p.from;
      hop.name = m_nameOf.value(p.from);
      hop.local = isLocal(p.from);
      hop.geo = hop.local ? GeoHit() : m_geo->lookup(p.from);
      hop.net = m_geo->network(p.from);
      lookupName(p.from);
    }
  }
  const HostRow::State before = h->state;
  if (reachedAt) {
    h->hops.resize(reachedAt);
    if (!h->everReached) emit event(RouteReached, ip, reachedAt);
    h->everReached = true;
    h->misses = 0;
  } else {
    // Past the last hop that ever answered there is nothing to list.
    while (!h->hops.isEmpty() && h->hops.last().recv == 0) h->hops.removeLast();
    ++h->misses;
  }
  if (h->everReached && h->misses < 3) h->state = HostRow::Reached;
  else h->state = h->rounds >= 2 ? HostRow::Unreached : HostRow::Tracing;
  if (h->state == HostRow::Unreached && before != HostRow::Unreached) emit event(RouteUnreached, ip, int(h->hops.size()));

  if (!m_homeFixed) findHome();
  judge(*h);
  emit updated();
}

void Engine::tick() {
  if (m_paused) return;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  // Rates are per second whatever the timer actually managed.
  const double perSec = m_lastTick && now > m_lastTick ? 1000.0 / double(now - m_lastTick) : 0.0;
  m_lastTick = now;
  if (++m_ticks % 30 == 0 && !m_homeFixed) findHome();

  struct Sum { qint64 in = 0, out = 0; };
  QHash<QString, Sum> moved;
  for (HostRow &h : m_hosts) {
    h.conns = 0;
    h.live = false;
    h.procs.clear();
    h.ports.clear();
  }
  QHash<quint64, QPair<qint64, qint64>> prev;
  m_connCount = 0;
  const QList<Conn> conns = m_conns.snapshot();
  for (const Conn &c : conns) {
    const QHostAddress a(c.remote);
    if (a.isNull() || a.isLoopback() || a.isMulticast() || a.isLinkLocal() || a.isBroadcast() ||
        c.remote == QLatin1String("0.0.0.0") || c.remote == QLatin1String("::") || m_own.contains(c.remote))
      continue;
    ++m_connCount;
    HostRow *h = find(c.remote);
    if (!h) {
      HostRow fresh;
      fresh.ip = c.remote;
      fresh.local = isLocal(c.remote);
      fresh.geo = fresh.local ? GeoHit() : m_geo->lookup(c.remote);
      fresh.net = m_geo->network(c.remote);
      fresh.name = m_nameOf.value(c.remote);
      fresh.firstSeen = now;
      fresh.state = m_auto ? HostRow::Waiting : HostRow::Off;
      m_index.insert(fresh.ip, int(m_hosts.size()));
      m_hosts << fresh;
      h = &m_hosts.last();
      lookupName(c.remote);
      emit event(HostAppeared, c.remote, 0);
    }
    ++h->conns;
    h->live = true;
    h->lastSeen = now;
    if (!c.proc.isEmpty() && !h->procs.contains(c.proc)) h->procs << c.proc;
    const QString port = QStringLiteral("%1/%2").arg(c.udp ? QStringLiteral("udp") : QStringLiteral("tcp")).arg(c.rport);
    if (!h->ports.contains(port)) h->ports << port;
    if (!c.counted) continue;
    const auto before = m_prev.constFind(c.id);
    const qint64 in = c.in - (before == m_prev.constEnd() ? 0 : before->first);
    const qint64 out = c.out - (before == m_prev.constEnd() ? 0 : before->second);
    h->total += qMax<qint64>(0, in) + qMax<qint64>(0, out);
    // A connection seen for the first time has its whole past in its
    // counters: that's in the total, and isn't this second's rate.
    if (before != m_prev.constEnd()) {
      moved[c.remote].in += qMax<qint64>(0, in);
      moved[c.remote].out += qMax<qint64>(0, out);
    }
    prev.insert(c.id, {c.in, c.out});
  }
  m_prev = prev;

  m_down = m_up = 0;
  bool removed = false;
  for (int i = int(m_hosts.size()) - 1; i >= 0; --i) {
    HostRow &h = m_hosts[i];
    const Sum s = moved.value(h.ip);
    h.rateIn = int(double(s.in) * perSec);
    h.rateOut = int(double(s.out) * perSec);
    m_down += h.rateIn;
    m_up += h.rateOut;
    if (!h.live && now - h.lastSeen > kKeepMs && h.ip != m_selected && !m_traces.contains(h.ip)) {
      emit event(HostLeft, h.ip, 0);
      m_hosts.removeAt(i);
      removed = true;
    }
  }
  if (removed) reindex();
  pump();
  emit updated();
}
