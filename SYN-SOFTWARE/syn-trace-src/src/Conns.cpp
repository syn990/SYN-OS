#include "Conns.h"

#include <QDateTime>
#include <QSet>

#include <arpa/inet.h>
#include <dirent.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
// The kernel's numbers for two TCP states (net/tcp_states.h), which no
// header that goes with linux/tcp.h has.
const unsigned kTcpClose = 7, kTcpListen = 10;

QString addrText(int family, const __be32 *a) {
  char buf[INET6_ADDRSTRLEN] = "";
  if (family == AF_INET6) {
    // An IPv4 connection on an IPv6 socket (::ffff:a.b.c.d) is IPv4.
    if (a[0] == 0 && a[1] == 0 && a[2] == htonl(0xffff)) inet_ntop(AF_INET, &a[3], buf, sizeof buf);
    else inet_ntop(AF_INET6, a, buf, sizeof buf);
  } else {
    inet_ntop(AF_INET, a, buf, sizeof buf);
  }
  return QString::fromLatin1(buf);
}
}  // namespace

void Conns::dump(int family, int protocol, QList<Conn> *out, QList<quint32> *inodes) {
  const int fd = ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_SOCK_DIAG);
  if (fd < 0) return;
  struct {
    nlmsghdr nlh;
    inet_diag_req_v2 req;
  } q{};
  q.nlh.nlmsg_len = sizeof q;
  q.nlh.nlmsg_type = SOCK_DIAG_BY_FAMILY;
  q.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
  q.req.sdiag_family = family;
  q.req.sdiag_protocol = protocol;
  // Everything but sockets that listen or are closed.
  q.req.idiag_states = protocol == IPPROTO_TCP ? ~((1u << kTcpListen) | (1u << kTcpClose)) : ~0u;
  q.req.idiag_ext = protocol == IPPROTO_TCP ? 1u << (INET_DIAG_INFO - 1) : 0;
  if (::send(fd, &q, sizeof q, 0) < 0) {
    ::close(fd);
    return;
  }

  static char buf[1 << 16];
  bool done = false;
  while (!done) {
    ssize_t n = ::recv(fd, buf, sizeof buf, 0);
    if (n <= 0) break;
    for (nlmsghdr *h = reinterpret_cast<nlmsghdr *>(buf); NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
      if (h->nlmsg_type == NLMSG_DONE || h->nlmsg_type == NLMSG_ERROR) {
        done = true;
        break;
      }
      auto *m = static_cast<inet_diag_msg *>(NLMSG_DATA(h));
      if (m->id.idiag_dport == 0) continue;   // UDP that isn't connected
      Conn c;
      c.id = (quint64(m->id.idiag_cookie[1]) << 32) | m->id.idiag_cookie[0];
      c.udp = protocol == IPPROTO_UDP;
      c.local = addrText(m->idiag_family, m->id.idiag_src);
      c.remote = addrText(m->idiag_family, m->id.idiag_dst);
      c.lport = ntohs(m->id.idiag_sport);
      c.rport = ntohs(m->id.idiag_dport);
      int len = int(h->nlmsg_len) - int(NLMSG_LENGTH(sizeof *m));
      for (rtattr *a = reinterpret_cast<rtattr *>(m + 1); RTA_OK(a, len); a = RTA_NEXT(a, len)) {
        if (a->rta_type != INET_DIAG_INFO) continue;
        // The kernel's tcp_info may be shorter than this build's.
        tcp_info ti{};
        memcpy(&ti, RTA_DATA(a), qMin(size_t(RTA_PAYLOAD(a)), sizeof ti));
        c.in = qint64(ti.tcpi_bytes_received);
        c.out = qint64(ti.tcpi_bytes_acked);
        c.counted = true;
      }
      c.inode = m->idiag_inode;
      if (c.inode) inodes->append(c.inode);
      out->append(c);
    }
  }
  ::close(fd);
}

// Which program has each socket open: /proc/<pid>/fd/* are links named
// "socket:[inode]". Walking all of /proc isn't free, so it's done when
// there's a socket nobody is known to own, and not more than every two
// seconds.
void Conns::findOwners(const QList<quint32> &inodes) {
  bool unknown = false;
  for (quint32 i : inodes) unknown = unknown || !m_owner.contains(i);
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!unknown || now - m_lastScan < 2000) return;
  m_lastScan = now;

  const QSet<quint32> wanted(inodes.begin(), inodes.end());
  QHash<quint32, QString> owner;
  DIR *proc = opendir("/proc");
  if (!proc) return;
  while (dirent *e = readdir(proc)) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    char path[320];
    snprintf(path, sizeof path, "/proc/%s/fd", e->d_name);
    DIR *fds = opendir(path);
    if (!fds) continue;
    QString name;
    while (dirent *f = readdir(fds)) {
      char link[640], target[64];
      snprintf(link, sizeof link, "/proc/%s/fd/%s", e->d_name, f->d_name);
      const ssize_t n = readlink(link, target, sizeof target - 1);
      if (n < 9 || strncmp(target, "socket:[", 8) != 0) continue;
      target[n] = 0;
      const quint32 inode = quint32(strtoul(target + 8, nullptr, 10));
      if (!wanted.contains(inode) || owner.contains(inode)) continue;
      if (name.isNull()) {
        name = QLatin1String("");
        snprintf(path, sizeof path, "/proc/%s/comm", e->d_name);
        if (FILE *comm = fopen(path, "r")) {
          char line[64] = "";
          if (fgets(line, sizeof line, comm)) name = QString::fromUtf8(line).trimmed();
          fclose(comm);
        }
      }
      owner.insert(inode, name);
    }
    closedir(fds);
  }
  closedir(proc);
  // Sockets not found stay known as nobody's, so they aren't the reason
  // for another walk every two seconds; one that appears is.
  for (quint32 i : inodes)
    if (!owner.contains(i)) owner.insert(i, QString());
  m_owner = owner;
}

QList<Conn> Conns::snapshot() {
  QList<Conn> out;
  QList<quint32> inodes;
  for (int family : {AF_INET, AF_INET6})
    for (int protocol : {IPPROTO_TCP, IPPROTO_UDP}) dump(family, protocol, &out, &inodes);
  findOwners(inodes);
  for (Conn &c : out) c.proc = m_owner.value(c.inode);
  return out;
}
