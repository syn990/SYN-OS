// Trace on Windows: the same probes, sent through the system's ICMP
// service (IcmpSendEcho2, Icmp6SendEcho2: what tracert uses), which any
// user may. One request per hop limit, all of a round in flight at once,
// each one's answer announced by its own event.
#include "Tracer.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <windows.h>

#include <chrono>
#include <cstring>

namespace {
using Clock = std::chrono::steady_clock;

const int kGapMs = 25;        // between one hop limit's probe and the next
const int kWaitMs = 1500;     // for an answer to a probe
const int kRoundMs = 1000;    // a round a second

double msSince(Clock::time_point t) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

struct Slot {
  HANDLE icmp = INVALID_HANDLE_VALUE;
  HANDLE event = nullptr;
  bool waiting = false;
  Clock::time_point sent;
  // Where Windows writes the answer: its reply, the echoed data, an
  // ICMP error's 8 bytes and an IO_STATUS_BLOCK fit several times over.
  alignas(8) unsigned char reply[256];
};

// An IPv6 answer as Windows lays it out (ICMPV6_ECHO_REPLY: the address
// is packed, so the answerer is at byte 6 and the status at byte 28).
const int kV6Addr = 6, kV6Status = 28;
}  // namespace

Trace::Trace(const QString &ip, int rounds, QObject *parent) : QThread(parent), m_ip(ip), m_rounds(rounds) {}

void Trace::run() {
  in_addr dst4{};
  sockaddr_in6 dst6{}, src6{};
  dst6.sin6_family = src6.sin6_family = AF_INET6;
  const QByteArray text = m_ip.toLatin1();
  bool v6 = false;
  if (inet_pton(AF_INET, text.constData(), &dst4) == 1) v6 = false;
  else if (inet_pton(AF_INET6, text.constData(), &dst6.sin6_addr) == 1) v6 = true;
  else {
    emit failed(m_ip, tr("not an address"));
    return;
  }

  Slot *socks = new Slot[kMaxTtl + 1];
  auto openSlot = [&](Slot &s) {
    s.icmp = v6 ? Icmp6CreateFile() : IcmpCreateFile();
    if (s.icmp == INVALID_HANDLE_VALUE) return false;
    s.event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return s.event != nullptr;
  };
  // Closing the handle is what calls a request off.
  auto closeSlot = [&](Slot &s) {
    if (s.icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(s.icmp);
    if (s.event) CloseHandle(s.event);
    s.icmp = INVALID_HANDLE_VALUE;
    s.event = nullptr;
    s.waiting = false;
  };

  QList<ProbeResult> results;

  // A request that's finished: who answered and what they said.
  auto readSlot = [&](int ttl, ProbeResult *res) {
    Slot &s = socks[ttl];
    s.waiting = false;
    DWORD status = 0;
    char who[INET6_ADDRSTRLEN] = "";
    if (v6) {
      if (Icmp6ParseReplies(s.reply, sizeof s.reply) == 0 && GetLastError() == IP_REQ_TIMED_OUT) return;
      memcpy(&status, s.reply + kV6Status, sizeof status);
      inet_ntop(AF_INET6, s.reply + kV6Addr, who, sizeof who);
      static const unsigned char none[16] = {};
      if (memcmp(s.reply + kV6Addr, none, 16) == 0) return;
    } else {
      const DWORD n = IcmpParseReplies(s.reply, sizeof s.reply);
      const auto *r = reinterpret_cast<const ICMP_ECHO_REPLY *>(s.reply);
      if (n == 0 && (GetLastError() == IP_REQ_TIMED_OUT || r->Address == 0)) return;
      status = r->Status;
      if (r->Address == 0) return;
      inet_ntop(AF_INET, &r->Address, who, sizeof who);
    }
    const QString from = QString::fromLatin1(who);
    if (status == IP_SUCCESS) {
      res->reached = true;
    } else if (status == IP_TTL_EXPIRED_TRANSIT || status == IP_TTL_EXPIRED_REASSEM) {
      // a router on the way
    } else if ((status >= IP_DEST_NET_UNREACHABLE && status <= IP_DEST_PORT_UNREACHABLE) ||
               status == IP_DEST_UNREACHABLE) {
      // Anything but "time exceeded" from the destination itself is the
      // destination answering.
      (from == m_ip ? res->reached : res->unreachable) = true;
    } else {
      return;   // timed out, or it couldn't be sent
    }
    res->from = res->reached ? m_ip : from;
    res->ms = msSince(s.sent);
  };

  // Wait up to ms for answers and take in those that came.
  auto pollFor = [&](int ms) {
    HANDLE events[kMaxTtl];
    DWORD n = 0;
    for (int ttl = 1; ttl <= kMaxTtl; ++ttl)
      if (socks[ttl].waiting) events[n++] = socks[ttl].event;
    if (n == 0) {
      Sleep(DWORD(ms));
      return;
    }
    if (WaitForMultipleObjects(n, events, FALSE, DWORD(ms)) == WAIT_TIMEOUT) return;
    for (int ttl = 1; ttl <= kMaxTtl && ttl <= results.size(); ++ttl)
      if (socks[ttl].waiting && WaitForSingleObject(socks[ttl].event, 0) == WAIT_OBJECT_0)
        readSlot(ttl, &results[ttl - 1]);
  };

  auto anyWaiting = [&] {
    for (int ttl = 1; ttl <= kMaxTtl; ++ttl)
      if (socks[ttl].waiting) return true;
    return false;
  };

  quint16 seq = 0;
  int destTtl = 0;      // the hop limit the destination answers at, once known
  int lastReplied = 0;  // the furthest hop that ever answered
  for (int r = 0; !m_stop.load() && (m_continuous.load() || r < m_rounds); ++r) {
    const auto roundStart = Clock::now();
    ++seq;
    // The first two rounds go the whole way; after them, a destination
    // that never answers isn't waited for past where the answers stop.
    const int limit = destTtl ? destTtl : (r < 2 ? kMaxTtl : qMin(kMaxTtl, lastReplied + 3));
    results.clear();
    int reachedAt = 0;
    auto noteReached = [&] {
      for (const ProbeResult &p : results)
        if (p.reached && (!reachedAt || p.ttl < reachedAt)) reachedAt = p.ttl;
    };

    for (int ttl = 1; ttl <= limit && !m_stop.load(); ++ttl) {
      if (reachedAt && ttl > reachedAt) break;
      ProbeResult res;
      res.ttl = ttl;
      results << res;
      Slot &s = socks[ttl];
      if (s.icmp == INVALID_HANDLE_VALUE && !openSlot(s)) {
        closeSlot(s);
        continue;
      }
      unsigned char pkt[12] = {static_cast<unsigned char>(seq >> 8), static_cast<unsigned char>(seq & 0xff),
                               0, 0, 'S', 'Y', 'N', '-', 'T', 'R', 'C', 'E'};
      IP_OPTION_INFORMATION opt{};
      opt.Ttl = static_cast<UCHAR>(ttl);
      memset(s.reply, 0, sizeof s.reply);
      ResetEvent(s.event);
      s.sent = Clock::now();
      const DWORD rc = v6 ? Icmp6SendEcho2(s.icmp, s.event, nullptr, nullptr, &src6, &dst6, pkt, sizeof pkt, &opt,
                                           s.reply, sizeof s.reply, kWaitMs)
                          : IcmpSendEcho2(s.icmp, s.event, nullptr, nullptr, dst4.s_addr, pkt, sizeof pkt, &opt,
                                          s.reply, sizeof s.reply, kWaitMs);
      // Sent, the answer to come: nothing yet and ERROR_IO_PENDING.
      if (rc == 0 && GetLastError() == ERROR_IO_PENDING) s.waiting = true;
      else if (rc != 0) readSlot(ttl, &results[ttl - 1]);   // answered already
      pollFor(kGapMs);
      noteReached();
    }
    // Windows gives up on each request after kWaitMs and says so, so
    // every one finishes; the half second past that is for one that
    // somehow doesn't.
    const auto deadline = Clock::now() + std::chrono::milliseconds(kWaitMs + 500);
    while (!m_stop.load() && anyWaiting() && Clock::now() < deadline) {
      pollFor(100);
      noteReached();
    }
    // Still out: its handle is closed, so nothing is written to the
    // reply later, under the next round's.
    for (int ttl = 1; ttl <= kMaxTtl; ++ttl)
      if (socks[ttl].waiting) closeSlot(socks[ttl]);
    if (m_stop.load()) break;

    if (reachedAt) results.resize(reachedAt);
    for (const ProbeResult &p : results)
      if (p.ms >= 0) lastReplied = qMax(lastReplied, p.ttl);
    // Known to answer at a hop limit and now doesn't there: the route
    // changed, so the next round looks the whole way again.
    destTtl = reachedAt;
    emit round(m_ip, results, false);

    while (!m_stop.load() && msSince(roundStart) < kRoundMs) Sleep(50);
  }
  for (int ttl = 1; ttl <= kMaxTtl; ++ttl) closeSlot(socks[ttl]);
  delete[] socks;
}
