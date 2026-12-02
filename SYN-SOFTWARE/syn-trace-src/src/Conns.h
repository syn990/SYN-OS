// This machine's connections, as the kernel lists them: every TCP
// connection and every connected UDP socket, with who it is to, how many
// bytes went each way (TCP), and the program that owns it.
//
// Read from the kernel's socket list (NETLINK_SOCK_DIAG, what `ss`
// reads); nothing is captured off the wire and no root is needed. The
// program is found by its open sockets in /proc, which shows this
// user's programs only: a connection of another user's has no name.
#pragma once

#include <QHash>
#include <QList>
#include <QString>

struct Conn {
  quint64 id = 0;         // the kernel's own number for the socket
  quint32 inode = 0;      // what /proc calls it
  bool udp = false;
  QString local, remote;  // addresses
  quint16 lport = 0, rport = 0;
  qint64 in = 0, out = 0; // bytes so far; TCP only
  bool counted = false;   // in/out are known
  QString proc;           // empty when it can't be seen
};

class Conns {
public:
  // Every connection there is right now, loopback and all.
  QList<Conn> snapshot();

private:
  void dump(int family, int protocol, QList<Conn> *out, QList<quint32> *inodes);
  void findOwners(const QList<quint32> &inodes);

  QHash<quint32, QString> m_owner;   // socket inode -> program
  qint64 m_lastScan = 0;
};
