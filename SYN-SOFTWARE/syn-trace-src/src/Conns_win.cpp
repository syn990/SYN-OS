// Conns on Windows: the TCP connections from the system's own table
// (GetExtendedTcpTable, what `netstat -o` reads), each with the process
// that owns it.
//
// What Windows doesn't give that Linux does:
//   - UDP: its table lists the sockets, not who they talk to, so there
//     are no UDP hosts here;
//   - bytes: a connection's counters (GetPerTcpConnectionEStats) are
//     for administrators only. Run as one, they're counted from when
//     SYN-TRACE first sees the connection; otherwise there are none.
#include "Conns.h"

#include <QFileInfo>
#include <QSet>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <tcpestats.h>
#include <windows.h>

#include <cstring>

namespace {
QString addrText(int family, const void *addr) {
  char buf[INET6_ADDRSTRLEN] = "";
  if (family == AF_INET6) {
    // An IPv4 connection on an IPv6 socket (::ffff:a.b.c.d) is IPv4.
    static const unsigned char mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    const auto *a = static_cast<const unsigned char *>(addr);
    if (memcmp(a, mapped, 12) == 0) inet_ntop(AF_INET, a + 12, buf, sizeof buf);
    else inet_ntop(AF_INET6, addr, buf, sizeof buf);
  } else {
    inet_ntop(AF_INET, addr, buf, sizeof buf);
  }
  return QString::fromLatin1(buf);
}

// The whole table of one address family, as bytes.
QByteArray tcpTable(int family) {
  QByteArray buf;
  DWORD size = 0;
  GetExtendedTcpTable(nullptr, &size, FALSE, family, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
  // It can grow between asking how big and asking for it.
  for (int tries = 0; tries < 4 && size; ++tries) {
    buf.resize(int(size));
    const DWORD rc = GetExtendedTcpTable(buf.data(), &size, FALSE, family, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
    if (rc == NO_ERROR) return buf;
    if (rc != ERROR_INSUFFICIENT_BUFFER) break;
  }
  return QByteArray();
}

// The counters are an administrator's: the first refusal is the last
// time they're asked for.
bool g_mayCount = true;
QSet<quint64> g_counting;   // connections whose counters are switched on

template <typename Row, typename Set, typename Get>
void count(Conn *c, Row *row, Set set, Get get) {
  if (!g_mayCount) return;
  if (!g_counting.contains(c->id)) {
    TCP_ESTATS_DATA_RW_v0 rw{};
    rw.EnableCollection = TRUE;
    const ULONG rc = set(row, TcpConnectionEstatsData, reinterpret_cast<PUCHAR>(&rw), 0, sizeof rw, 0);
    if (rc == ERROR_ACCESS_DENIED) g_mayCount = false;
    if (rc != NO_ERROR) return;
    g_counting.insert(c->id);
  }
  TCP_ESTATS_DATA_ROD_v0 rod{};
  if (get(row, TcpConnectionEstatsData, nullptr, 0, 0, nullptr, 0, 0, reinterpret_cast<PUCHAR>(&rod), 0,
          sizeof rod) != NO_ERROR)
    return;
  c->in = qint64(rod.DataBytesIn);
  c->out = qint64(rod.DataBytesOut);
  c->counted = true;
}

// A connection has no number of its own here: its two ends and its
// owner make one.
quint64 idOf(const Conn &c) {
  return quint64(qHash(c.local)) * 31 + quint64(qHash(c.remote)) * 17 + (quint64(c.lport) << 16 | c.rport) +
         (quint64(c.inode) << 32);
}

// A process's program: "firefox" of C:\...\firefox.exe. Empty for one
// this user may not ask about (another user's, the system's).
QString programOf(DWORD pid) {
  QString name;
  const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return name;
  wchar_t path[1024];
  DWORD len = DWORD(std::size(path));
  if (QueryFullProcessImageNameW(h, 0, path, &len)) name = QFileInfo(QString::fromWCharArray(path, int(len))).completeBaseName();
  CloseHandle(h);
  return name;
}
}  // namespace

// `inode` is the owning process here, which is what it's for.
void Conns::dump(int family, int protocol, QList<Conn> *out, QList<quint32> *pids) {
  if (protocol != IPPROTO_TCP) return;
  const QByteArray buf = tcpTable(family);
  if (buf.isEmpty()) return;
  if (family == AF_INET) {
    const auto *table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID *>(buf.constData());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
      const MIB_TCPROW_OWNER_PID &r = table->table[i];
      if (r.dwState == MIB_TCP_STATE_LISTEN || r.dwState == MIB_TCP_STATE_CLOSED || r.dwRemotePort == 0) continue;
      Conn c;
      c.local = addrText(AF_INET, &r.dwLocalAddr);
      c.remote = addrText(AF_INET, &r.dwRemoteAddr);
      c.lport = ntohs(u_short(r.dwLocalPort));
      c.rport = ntohs(u_short(r.dwRemotePort));
      c.inode = r.dwOwningPid;
      c.id = idOf(c);
      MIB_TCPROW row{};
      row.dwState = r.dwState;
      row.dwLocalAddr = r.dwLocalAddr;
      row.dwLocalPort = r.dwLocalPort;
      row.dwRemoteAddr = r.dwRemoteAddr;
      row.dwRemotePort = r.dwRemotePort;
      count(&c, &row, SetPerTcpConnectionEStats, GetPerTcpConnectionEStats);
      pids->append(c.inode);
      out->append(c);
    }
  } else {
    const auto *table = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID *>(buf.constData());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
      const MIB_TCP6ROW_OWNER_PID &r = table->table[i];
      if (r.dwState == MIB_TCP_STATE_LISTEN || r.dwState == MIB_TCP_STATE_CLOSED || r.dwRemotePort == 0) continue;
      Conn c;
      c.local = addrText(AF_INET6, r.ucLocalAddr);
      c.remote = addrText(AF_INET6, r.ucRemoteAddr);
      c.lport = ntohs(u_short(r.dwLocalPort));
      c.rport = ntohs(u_short(r.dwRemotePort));
      c.inode = r.dwOwningPid;
      c.id = idOf(c);
      MIB_TCP6ROW row{};
      row.State = MIB_TCP_STATE(r.dwState);
      memcpy(&row.LocalAddr, r.ucLocalAddr, 16);
      row.dwLocalScopeId = r.dwLocalScopeId;
      row.dwLocalPort = r.dwLocalPort;
      memcpy(&row.RemoteAddr, r.ucRemoteAddr, 16);
      row.dwRemoteScopeId = r.dwRemoteScopeId;
      row.dwRemotePort = r.dwRemotePort;
      count(&c, &row, SetPerTcp6ConnectionEStats, GetPerTcp6ConnectionEStats);
      pids->append(c.inode);
      out->append(c);
    }
  }
}

// Which program each process is. Kept while the process has a
// connection: a number that's gone and comes back is another program.
void Conns::findOwners(const QList<quint32> &pids) {
  QHash<quint32, QString> owner;
  for (quint32 pid : pids) {
    if (owner.contains(pid)) continue;
    const auto known = m_owner.constFind(pid);
    owner.insert(pid, known != m_owner.constEnd() ? known.value() : programOf(pid));
  }
  m_owner = owner;
}

QList<Conn> Conns::snapshot() {
  QList<Conn> out;
  QList<quint32> pids;
  for (int family : {AF_INET, AF_INET6}) dump(family, IPPROTO_TCP, &out, &pids);
  findOwners(pids);
  QSet<quint64> counting;
  for (Conn &c : out) {
    c.proc = m_owner.value(c.inode);
    if (g_counting.contains(c.id)) counting.insert(c.id);
  }
  g_counting = counting;
  return out;
}
