#include "Tracer.h"

#include <arpa/inet.h>
#include <linux/errqueue.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>

namespace {
using Clock = std::chrono::steady_clock;

const int kGapMs = 25;        // between one hop limit's probe and the next
const int kWaitMs = 1500;     // for answers, after the last probe of a round
const int kRoundMs = 1000;    // a round a second
const int kUdpPort = 33434;   // traceroute's

double msSince(Clock::time_point t) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

struct Slot {
  int fd = -1;
  bool waiting = false;
  Clock::time_point sent;
};

QString addrText(const sockaddr *sa) {
  char buf[INET6_ADDRSTRLEN] = "";
  if (sa->sa_family == AF_INET) inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(sa)->sin_addr, buf, sizeof buf);
  else if (sa->sa_family == AF_INET6)
    inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6 *>(sa)->sin6_addr, buf, sizeof buf);
  return QString::fromLatin1(buf);
}
}  // namespace

Trace::Trace(const QString &ip, int rounds, QObject *parent) : QThread(parent), m_ip(ip), m_rounds(rounds) {}

void Trace::run() {
  sockaddr_storage dst{};
  socklen_t dstLen = 0;
  int family = 0;
  const QByteArray text = m_ip.toLatin1();
  {
    auto *d4 = reinterpret_cast<sockaddr_in *>(&dst);
    auto *d6 = reinterpret_cast<sockaddr_in6 *>(&dst);
    if (inet_pton(AF_INET, text.constData(), &d4->sin_addr) == 1) {
      family = d4->sin_family = AF_INET;
      dstLen = sizeof(sockaddr_in);
    } else if (inet_pton(AF_INET6, text.constData(), &d6->sin6_addr) == 1) {
      family = d6->sin6_family = AF_INET6;
      dstLen = sizeof(sockaddr_in6);
    } else {
      emit failed(m_ip, tr("not an address"));
      return;
    }
  }
  const bool v6 = family == AF_INET6;

  // A ping socket if the kernel gives this user one, UDP if not.
  bool udp = false;
  {
    const int fd = ::socket(family, SOCK_DGRAM | SOCK_CLOEXEC, v6 ? int(IPPROTO_ICMPV6) : int(IPPROTO_ICMP));
    if (fd < 0) udp = true;
    else ::close(fd);
  }

  Slot socks[kMaxTtl + 1];
  auto openSlot = [&](int ttl) {
    const int fd = ::socket(family, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
                            udp ? IPPROTO_UDP : (v6 ? int(IPPROTO_ICMPV6) : int(IPPROTO_ICMP)));
    if (fd < 0) return -1;
    const int on = 1;
    if (v6) {
      setsockopt(fd, IPPROTO_IPV6, IPV6_UNICAST_HOPS, &ttl, sizeof ttl);
      setsockopt(fd, IPPROTO_IPV6, IPV6_RECVERR, &on, sizeof on);
    } else {
      setsockopt(fd, IPPROTO_IP, IP_TTL, &ttl, sizeof ttl);
      setsockopt(fd, IPPROTO_IP, IP_RECVERR, &on, sizeof on);
    }
    sockaddr_storage to = dst;
    if (udp) {
      if (v6) reinterpret_cast<sockaddr_in6 *>(&to)->sin6_port = htons(kUdpPort + ttl);
      else reinterpret_cast<sockaddr_in *>(&to)->sin_port = htons(kUdpPort + ttl);
    }
    if (::connect(fd, reinterpret_cast<sockaddr *>(&to), dstLen) < 0) {
      ::close(fd);
      return -1;
    }
    return fd;
  };

  quint16 seq = 0;
  QList<ProbeResult> results;

  // Everything waiting on a hop limit's socket: the error queue (what
  // routers answered) and, on a ping socket, the echo reply. With no
  // result to fill in, it is thrown away: answers to an earlier round.
  auto readSlot = [&](int ttl, ProbeResult *res) {
    Slot &s = socks[ttl];
    for (;;) {
      unsigned char data[512];
      char ctrl[512];
      sockaddr_storage from{};
      iovec iov{data, sizeof data};
      msghdr msg{};
      msg.msg_name = &from;
      msg.msg_namelen = sizeof from;
      msg.msg_iov = &iov;
      msg.msg_iovlen = 1;
      msg.msg_control = ctrl;
      msg.msg_controllen = sizeof ctrl;
      const ssize_t n = recvmsg(s.fd, &msg, MSG_ERRQUEUE | MSG_DONTWAIT);
      if (n < 0) break;
      for (cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
        const bool err4 = c->cmsg_level == SOL_IP && c->cmsg_type == IP_RECVERR;
        const bool err6 = c->cmsg_level == SOL_IPV6 && c->cmsg_type == IPV6_RECVERR;
        if (!err4 && !err6) continue;
        auto *ee = reinterpret_cast<sock_extended_err *>(CMSG_DATA(c));
        if (ee->ee_origin != SO_EE_ORIGIN_ICMP && ee->ee_origin != SO_EE_ORIGIN_ICMP6) continue;
        if (!res || !s.waiting) continue;
        // A ping socket hands back the echo that was sent, its sequence
        // number in it: an answer to another round isn't this one's.
        if (!udp && n >= 8 && ((data[6] << 8) | data[7]) != seq) continue;
        const QString who = addrText(SO_EE_OFFENDER(ee));
        if (who.isEmpty()) continue;
        const bool exceeded = v6 ? ee->ee_type == 3 : ee->ee_type == 11;
        res->from = who;
        res->ms = msSince(s.sent);
        // Anything but "time exceeded" from the destination itself is
        // the destination answering (UDP: its "port unreachable").
        if (!exceeded) (who == m_ip ? res->reached : res->unreachable) = true;
        s.waiting = false;
      }
    }
    for (;;) {
      unsigned char data[512];
      const ssize_t n = recv(s.fd, data, sizeof data, MSG_DONTWAIT);
      if (n < 0) break;
      if (udp || !res || !s.waiting || n < 8) continue;
      if (data[0] != (v6 ? 129 : 0) || ((data[6] << 8) | data[7]) != seq) continue;
      res->from = m_ip;
      res->ms = msSince(s.sent);
      res->reached = true;
      s.waiting = false;
    }
    // An error leaves itself on the socket for the next call to trip on.
    int soerr = 0;
    socklen_t len = sizeof soerr;
    getsockopt(s.fd, SOL_SOCKET, SO_ERROR, &soerr, &len);
  };

  auto pollFor = [&](int ms) {
    pollfd fds[kMaxTtl];
    int ttls[kMaxTtl], n = 0;
    for (int ttl = 1; ttl <= kMaxTtl; ++ttl) {
      if (socks[ttl].fd < 0 || !socks[ttl].waiting) continue;
      fds[n] = {socks[ttl].fd, POLLIN, 0};
      ttls[n++] = ttl;
    }
    if (n == 0) {
      usleep(ms * 1000);
      return;
    }
    if (poll(fds, n, ms) <= 0) return;
    for (int i = 0; i < n; ++i)
      if (fds[i].revents && ttls[i] <= results.size()) readSlot(ttls[i], &results[ttls[i] - 1]);
  };

  auto anyWaiting = [&] {
    for (int ttl = 1; ttl <= kMaxTtl; ++ttl)
      if (socks[ttl].waiting) return true;
    return false;
  };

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
      if (s.fd < 0) s.fd = openSlot(ttl);
      if (s.fd < 0) continue;
      readSlot(ttl, nullptr);
      unsigned char pkt[16] = {static_cast<unsigned char>(v6 ? 128 : 8), 0, 0, 0, 0, 0,
                               static_cast<unsigned char>(seq >> 8), static_cast<unsigned char>(seq & 0xff),
                               'S', 'Y', 'N', '-', 'T', 'R', 'C', 'E'};
      s.sent = Clock::now();
      ssize_t sent = ::send(s.fd, pkt, sizeof pkt, 0);
      if (sent < 0) sent = ::send(s.fd, pkt, sizeof pkt, 0);
      s.waiting = sent >= 0;
      pollFor(kGapMs);
      noteReached();
    }
    const auto deadline = Clock::now() + std::chrono::milliseconds(kWaitMs);
    while (!m_stop.load() && anyWaiting() && Clock::now() < deadline) {
      pollFor(100);
      noteReached();
    }
    for (int ttl = 1; ttl <= kMaxTtl; ++ttl) socks[ttl].waiting = false;
    if (m_stop.load()) break;

    if (reachedAt) results.resize(reachedAt);
    for (const ProbeResult &p : results)
      if (p.ms >= 0) lastReplied = qMax(lastReplied, p.ttl);
    // Known to answer at a hop limit and now doesn't there: the route
    // changed, so the next round looks the whole way again.
    destTtl = reachedAt;
    emit round(m_ip, results, udp);

    while (!m_stop.load() && msSince(roundStart) < kRoundMs) usleep(50 * 1000);
  }
  for (int ttl = 1; ttl <= kMaxTtl; ++ttl)
    if (socks[ttl].fd >= 0) ::close(socks[ttl].fd);
}
