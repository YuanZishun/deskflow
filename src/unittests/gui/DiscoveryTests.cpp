/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/Discovery.h"

#include <QNetworkDatagram>
#include <QSignalSpy>
#include <QTest>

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
};

} // namespace deskflow::gui

QTEST_GUILESS_MAIN(deskflow::gui::DiscoveryTests)
#include "DiscoveryTests.moc"
