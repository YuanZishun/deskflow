/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/Discovery.h"

#include <QNetworkDatagram>
#include <QSignalSpy>
#include <QTest>
#include <algorithm>

namespace deskflow::gui {

class DiscoveryTests : public QObject
{
  Q_OBJECT

  QNetworkInterface m_loopback;

  static QNetworkDatagram datagram(const QByteArray &message, QHostAddress source = QHostAddress::LocalHost)
  {
    QNetworkDatagram result(message, QHostAddress(QStringLiteral("239.255.24.80")), 0);
    result.setSender(source, 0);
    return result;
  }

  // Capture datagrams on isolated loopback sockets. Recreate the receiving
  // interface metadata because the two test sockets use different free ports.
  bool bindTestSocket(Discovery &d, char id)
  {
    if (!d.m_socket.bind(QHostAddress::LocalHost, 0))
      return false;
    disconnect(&d.m_socket, &QUdpSocket::readyRead, &d, &Discovery::readPending);
    d.m_interfaces = {m_loopback};
    d.m_id = QByteArray(32, id);
    d.m_pairingPort = 49153;
    d.m_announcement = "peer 49153 test";
    d.m_heartbeat.start(60000);
    return true;
  }

  static QByteArray capture(Discovery &d)
  {
    if (!d.m_socket.hasPendingDatagrams() && !d.m_socket.waitForReadyRead(1500))
      return {};
    return d.m_socket.receiveDatagram().data();
  }

  QNetworkDatagram direct(const Discovery &d, const QByteArray &data)
  {
    const auto port = d.m_socket.localPort();
    QNetworkDatagram packet(data, QHostAddress::LocalHost, port);
    packet.setSender(QHostAddress::LocalHost, port);
    packet.setInterfaceIndex(m_loopback.index());
    return packet;
  }

public:
  static bool startCheck(Discovery &discovery)
  {
    // Do not share the production port with a running app during LAN tests.
    return discovery.startOnPort("DeskLink-Test", 49153, 49154);
  }

private Q_SLOTS:
  void initTestCase()
  {
    const auto interfaces = QNetworkInterface::allInterfaces();
    for (const auto &iface : interfaces) {
      if (!iface.flags().testFlag(QNetworkInterface::IsLoopBack))
        continue;
      const auto addresses = iface.addressEntries();
      for (const auto &entry : addresses) {
        if (entry.ip() == QHostAddress::LocalHost)
          m_loopback = iface;
      }
    }
    if (!m_loopback.isValid())
      QSKIP("No IPv4 loopback interface");
  }

  void twoInstances()
  {
    // Only use the loopback interface and an OS-assigned port, never the
    // production LAN group on a physical interface.
    Discovery first, second;
    QSignalSpy errors(&first, &Discovery::error);
    if (!first.open("desk-a", 41001, {m_loopback}, 0))
      QSKIP("UDP multicast is unavailable on the loopback interface");
    const auto udpPort = first.m_socket.localPort();
    QVERIFY(udpPort);
    first.m_nextAnnouncement = QDeadlineTimer();
    QVERIFY(second.open("desk-b", 41002, {m_loopback}, udpPort));
    QTRY_COMPARE(first.nearby().size(), 1);
    QTRY_COMPARE(second.nearby().size(), 1);
    const auto peer = first.nearby().first().toMap();
    QCOMPARE(peer.value("host").toString(), QStringLiteral("127.0.0.1"));
    QCOMPARE(peer.value("name").toString(), QStringLiteral("desk-b"));
    QCOMPARE(peer.value("port").toUInt(), 41002U);
    QCOMPARE(peer.value("online"), QVariant(false));
    QCOMPARE(peer.value("paired"), QVariant(false));
    QCOMPARE(second.nearby().first().toMap().value("name").toString(), QStringLiteral("desk-a"));

    first.stop();
    QVERIFY(first.nearby().isEmpty());
    QTRY_VERIFY(second.nearby().isEmpty());
    second.m_nextAnnouncement = QDeadlineTimer();
    QVERIFY(first.open("hidden", 0, {m_loopback}, udpPort));
    QVERIFY(first.m_announcement.isEmpty());
    QTRY_COMPARE(first.nearby().size(), 1);
    QVERIFY(second.nearby().isEmpty());
    QVERIFY(errors.isEmpty());
  }

  void rejectInvalidName()
  {
    Discovery d;
    QSignalSpy errors(&d, &Discovery::error);
    QVERIFY(!d.open("bad\nname", 41001, {m_loopback}, 0));
    QCOMPARE(errors.count(), 1);
    QVERIFY(!d.m_heartbeat.isActive());
  }

  void rejectInvalidFrames()
  {
    Discovery d;
    d.m_interfaces = {m_loopback};
    d.m_id = QByteArray(32, 'a');
    const QByteArray prefix = "Deskflow/1 " + QByteArray(32, 'b') + " ";
    const QByteArray valid = prefix + "peer 41000 target";
    QVERIFY(!d.receive(datagram("Deskflow/1 " + d.m_id + " peer 41000 self")));
    QVERIFY(!d.receive(datagram("Deskflow/1 short peer 41000 target")));
    QVERIFY(!d.receive(datagram("Deskflow/2 " + QByteArray(32, 'b') + " peer 41000 target")));
    QVERIFY(!d.receive(datagram(valid, QHostAddress(QStringLiteral("192.0.2.1")))));
    auto wrongPort = datagram(valid);
    wrongPort.setSender(QHostAddress::LocalHost, 12345);
    QVERIFY(!d.receive(wrongPort));
    for (const auto &payload :
         {"unknown 1 target", "peer 0 target", "peer 65536 target", "peer -1 target", "peer 01 target", "peer 41000 ",
          "peer 41000 host other", "peer 41000 host\n", "peer 41000 <b>host</b>", "gone extra"})
      QVERIFY(!d.receive(datagram(prefix + payload)));
    QVERIFY(!d.receive(datagram(valid + QByteArray(300, 'a'))));
    QVERIFY(d.nearby().isEmpty());
  }

  void deduplicateAndExpire()
  {
    Discovery d;
    d.m_interfaces = {m_loopback};
    QSignalSpy spy(&d, &Discovery::changed);
    const QByteArray prefix = "Deskflow/1 " + QByteArray(32, 'b') + " ";
    const auto valid = datagram(prefix + "peer 41000 desk-1");
    QVERIFY(d.receive(valid));
    d.m_peers.first().expires = QDeadlineTimer();
    QVERIFY(!d.receive(valid));
    d.expire();
    QCOMPARE(d.nearby().size(), 1);
    QVERIFY(spy.isEmpty());
    QVERIFY(!d.receive(datagram(prefix + "peer 41000 desk-2")));
    QVERIFY(!d.receive(datagram(prefix + "peer 41002 desk-1")));
    QCOMPARE(d.nearby().first().toMap().value("name").toString(), QStringLiteral("desk-1"));
    d.m_peers.first().expires = QDeadlineTimer();
    d.expire();
    QVERIFY(d.nearby().isEmpty());
    QCOMPARE(spy.count(), 1);
  }

  void directedAnnouncements()
  {
    Discovery d;
    d.m_interfaces = {m_loopback};
    const QByteArray prefix = "Deskflow/1 " + QByteArray(32, 'b') + " ";
    auto announcement = datagram(prefix + "peer 41000 desk");
    announcement.setDestination(QHostAddress("192.0.2.11"), 0);
    QVERIFY(!d.receive(announcement));
    announcement.setDestination(QHostAddress::LocalHost, 0);
    QVERIFY(d.receive(announcement));
    announcement.setData(prefix + "gone");
    QVERIFY(!d.receive(announcement));
    QCOMPARE(d.nearby().size(), 1);
    QVERIFY(d.receive(datagram(prefix + "gone")));
  }

  void dnsServiceCandidates()
  {
    Discovery d;
    d.m_id = QByteArray(32, 'a');
    d.m_lan = d.m_interfaces = {m_loopback};
    const uint index = m_loopback.index();
    const QByteArray id(32, 'b');
    const QHostAddress other("127.0.0.2");
    QSignalSpy changes(&d, &Discovery::changed);
    d.serviceFound(id, "remote", other, 41002, index + 1);
    d.serviceFound(id, "remote", QHostAddress::LocalHost, 41002, index);
    d.serviceFound(id, "remote", QHostAddress("192.0.2.1"), 41002, index);
    d.serviceFound(id, "remote", other, 0, index);
    d.serviceFound(id, "bad name", other, 41002, index);
    d.serviceFound(d.m_id, "remote", other, 41002, index);
    QVERIFY(d.nearby().isEmpty());

    // Some systems configure a /32 loopback. Use the shared cache directly there.
    if (other.isInSubnet(
            m_loopback.addressEntries().first().ip(), m_loopback.addressEntries().first().prefixLength()
        )) {
      d.serviceFound(id, "remote", other, 41002, index);
      QCOMPARE(changes.count(), 1);
      QCOMPARE(d.nearby().first().toMap().value("paired"), QVariant(false));
      QCOMPARE(d.nearby().first().toMap().value("host").toString(), other.toString());
    } else {
      QVERIFY(d.remember(id, "remote", other, 41002, index));
    }
    QVERIFY(!d.remember(id, "remote", other, 41002));
    QCOMPARE(d.nearby().size(), 1);
    d.serviceRemoved(id, index + 1);
    QCOMPARE(d.nearby().size(), 1);
    d.serviceRemoved(id, index);
    QVERIFY(d.nearby().isEmpty());
  }

  void boundedCache()
  {
    Discovery d;
    d.m_interfaces = {m_loopback};
    for (int i = 0; i < 100; ++i) {
      const auto id = QByteArray::number(i, 16).rightJustified(32, '0');
      d.receive(datagram("Deskflow/1 " + id + " peer 41000 desk"));
    }
    QCOMPARE(d.nearby().size(), 64);
  }

  void invitationRoundTrip()
  {
    Discovery issuer, requester;
    QVERIFY(bindTestSocket(issuer, 'a'));
    QVERIFY(bindTestSocket(requester, 'b'));
    const QHostAddress host(QHostAddress::LocalHost);
    const QByteArray nonce(32, 'c'), next(32, 'd');
    QSignalSpy callbacks(&issuer, &Discovery::callbackRequested);
    QVERIFY(issuer.remember(requester.m_id, "test", host, 49153, m_loopback.index()));
    const auto peer = capture(issuer);
    QCOMPARE(peer, "Deskflow/1 " + issuer.m_id + " peer 49153 test");
    const auto offer = capture(issuer);
    const auto prefix = "Deskflow/1 " + issuer.m_id + " offer " + requester.m_id + ' ';
    QVERIFY(offer.startsWith(prefix));
    QCOMPARE(offer.size(), prefix.size() + 32);

    // An out-of-order offer alone cannot create a peer.
    requester.receive(direct(requester, offer));
    QVERIFY(requester.receive(direct(requester, peer)));
    QVERIFY(!requester.requestCallback(host, 49153, nonce));
    requester.receive(direct(requester, offer));
    QVERIFY(!requester.requestCallback(host, 24802, nonce));
    QVERIFY(!requester.requestCallback(QHostAddress("192.0.2.33"), 49153, nonce));
    QVERIFY(!requester.requestCallback(host, 49153, QByteArray(32, 'G')));
    QVERIFY(!requester.requestCallback(host, 49153, nonce + "\n"));
    QVERIFY(requester.requestCallback(host, 49153, nonce));
    const auto reply = capture(requester);
    const auto response = "Deskflow/1 " + requester.m_id + " callback " + issuer.m_id + ' ';
    QCOMPARE(reply, response + offer.right(32) + ' ' + nonce);
    requester.receive(direct(requester, offer));
    QVERIFY(!requester.requestCallback(host, 49153, next));
    issuer.receive(direct(issuer, reply));
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(callbacks.first().at(0).value<QHostAddress>(), host);
    QCOMPARE(callbacks.first().at(1).toUInt(), 49153u);
    QCOMPARE(callbacks.first().at(2).toByteArray(), nonce);

    // The role request can follow pairing without waiting for a heartbeat.
    const auto fresh = capture(issuer);
    QVERIFY(fresh.startsWith(prefix));
    QVERIFY(fresh != offer);
    issuer.receive(direct(issuer, reply));
    issuer.receive(direct(issuer, response + fresh.right(32) + ' ' + nonce));
    QCOMPARE(callbacks.size(), 1);
    requester.receive(direct(requester, fresh));
    QVERIFY(!requester.requestCallback(host, 49153, nonce));
    QVERIFY(requester.requestCallback(host, 49153, next));
    issuer.receive(direct(issuer, capture(requester)));
    QCOMPARE(callbacks.size(), 2);
    QCOMPARE(callbacks.last().at(2).toByteArray(), next);
    requester.stop();
    QVERIFY(!requester.requestCallback(host, 49153, QByteArray(32, 'e')));
  }

  void rejectUnsafeCallbacks()
  {
    Discovery d;
    QVERIFY(bindTestSocket(d, 'a'));
    const QByteArray id(32, 'b'), nonce(32, 'c'), other(32, 'd');
    QVERIFY(d.remember(id, "test", QHostAddress::LocalHost, 49153, m_loopback.index()));
    auto &peer = d.m_peers.first();
    const auto token = peer.issued.challenge;
    QCOMPARE(token.size(), 32);
    const auto prefix = "Deskflow/1 " + id + " callback ";
    const auto reply = prefix + d.m_id + ' ' + token + ' ' + nonce;
    QSignalSpy spy(&d, &Discovery::callbackRequested);
    for (const auto &bad :
         {reply + " 24802", prefix + other + ' ' + token + ' ' + nonce, prefix + d.m_id + ' ' + other + ' ' + nonce,
          prefix + d.m_id + ' ' + token + ' ' + nonce.toUpper(),
          "Deskflow/1 " + other + " callback " + d.m_id + ' ' + token + ' ' + nonce}) {
      d.receive(direct(d, bad));
    }
    const auto udpPort = d.m_socket.localPort();
    auto packet = direct(d, reply);
    packet.setDestination(QHostAddress("239.255.24.80"), udpPort);
    d.receive(packet);
    packet.setDestination(QHostAddress::LocalHost, udpPort);
    packet.setInterfaceIndex(m_loopback.index() + 1);
    d.receive(packet);
    packet.setInterfaceIndex(m_loopback.index());
    packet.setSender(QHostAddress::LocalHost, udpPort == 1 ? 2 : 1);
    d.receive(packet);
    packet.setSender(QHostAddress("192.0.2.2"), udpPort);
    d.receive(packet);

    packet = direct(d, reply);
    d.m_pairingPort = 0;
    d.receive(packet);
    d.m_pairingPort = 49153;
    peer.port = 24802;
    d.receive(packet);
    peer.port = 49153;
    peer.serviceIndex = 0;
    d.receive(packet);
    peer.serviceIndex = m_loopback.index();
    peer.serviceExpires = QDeadlineTimer();
    d.receive(packet);
    peer.serviceExpires = QDeadlineTimer(60000);
    peer.expires = QDeadlineTimer();
    d.receive(packet);
    peer.expires = QDeadlineTimer(60000);
    peer.issued.expires = QDeadlineTimer();
    d.receive(packet);
    QVERIFY(spy.isEmpty());

    const auto offer = "Deskflow/1 " + id + " offer " + d.m_id + ' ' + token;
    packet = direct(d, offer);
    packet.setDestination(QHostAddress("239.255.24.80"), udpPort);
    d.receive(packet);
    QVERIFY(peer.received.challenge.isEmpty());
    d.receive(direct(d, offer));
    peer.received.expires = QDeadlineTimer();
    d.receive(direct(d, offer)); // Replays cannot extend the original deadline.
    QVERIFY(!d.requestCallback(QHostAddress::LocalHost, 49153, nonce));
    d.serviceRemoved(id, m_loopback.index());
    QVERIFY(d.nearby().isEmpty());
    d.receive(direct(d, reply));
    QVERIFY(spy.isEmpty());
  }

  void callbackBurstLimit()
  {
    Discovery d;
    QVERIFY(bindTestSocket(d, 'a'));
    const QByteArray id(32, 'b');
    QVERIFY(d.remember(id, "test", QHostAddress::LocalHost, 49153, m_loopback.index()));
    const auto prefix = "Deskflow/1 " + id + " callback " + d.m_id + ' ';
    QSignalSpy spy(&d, &Discovery::callbackRequested);
    for (int i = 0; i < 7; ++i) {
      d.receive(direct(d, prefix + d.m_peers.first().issued.challenge + ' ' + QByteArray(32, '0' + i)));
    }
    QCOMPARE(spy.size(), 6);
    d.m_callbackWindow = QDeadlineTimer();
    d.receive(direct(d, prefix + d.m_peers.first().issued.challenge + ' ' + QByteArray(32, '7')));
    QCOMPARE(spy.size(), 7);
  }
};

} // namespace deskflow::gui

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  if (argc == 3 && qstrcmp(argv[1], "--check-lan") == 0) {
    // Opt-in cross-host check only. No code, real profile or keyboard service.
    const QHostAddress target(QString::fromLocal8Bit(argv[2]));
    deskflow::gui::Discovery d;
    if (target.protocol() != QAbstractSocket::IPv4Protocol || !deskflow::gui::DiscoveryTests::startCheck(d))
      return 2;
    const bool seen = QTest::qWaitFor(
        [&] {
          const auto peers = d.nearby();
          return std::ranges::any_of(peers, [&](const QVariant &item) {
            const auto peer = item.toMap();
            return peer["host"].toString() == target.toString() && peer["name"].toString() == "DeskLink-Test" &&
                   peer["port"].toUInt() == 49153 && !peer["paired"].toBool();
          });
        },
        18000
    );
    if (seen)
      QTest::qWait(1800);
    return seen ? 0 : 3;
  }
  deskflow::gui::DiscoveryTests tests;
  return QTest::qExec(&tests, argc, argv);
}
#include "DiscoveryTests.moc"
