// The route to one address this machine is connected to, hop by hop.
//
// A probe is a packet sent with a small hop limit: the router it runs out
// at answers with an ICMP "time exceeded", and that answer's sender is
// the hop. One socket per hop limit, so an answer says which hop it is
// by the socket it arrives on. All of it without root:
//   - ICMP echo on a datagram ("ping") socket, where the kernel allows
//     the user one (net.ipv4.ping_group_range), the answers read from
//     the socket's error queue (IP_RECVERR);
//   - otherwise UDP to the ports traceroute uses, read the same way.
// On Windows (Tracer_win.cpp) the probes are ICMP echoes sent through
// the system's ICMP service, a request per hop limit.
//
// A Trace is a thread: it sends a round a second and reports each round.
#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QThread>

#include <atomic>

struct ProbeResult {
  int ttl = 0;
  QString from;              // who answered; empty when nobody did
  double ms = -1;            // how long the answer took; < 0 when lost
  bool reached = false;      // the answer is the destination's own
  bool unreachable = false;  // a router answered that it can't deliver
};
Q_DECLARE_METATYPE(ProbeResult)

class Trace : public QThread {
  Q_OBJECT
public:
  static constexpr int kMaxTtl = 30;

  // rounds: how many to send before finishing by itself.
  Trace(const QString &ip, int rounds, QObject *parent = nullptr);

  QString ip() const { return m_ip; }
  // Keep sending a round a second past `rounds`, until told otherwise.
  void setContinuous(bool on) { m_continuous.store(on); }
  void stop() { m_stop.store(true); }

signals:
  // One result per hop limit tried this round, the nearest first.
  void round(const QString &ip, const QList<ProbeResult> &results, bool udp);
  void failed(const QString &ip, const QString &why);

protected:
  void run() override;

private:
  QString m_ip;
  int m_rounds;
  std::atomic<bool> m_continuous{false}, m_stop{false};
};
