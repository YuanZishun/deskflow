/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "NetworkMonitorTests.h"

#include "gui/core/NetworkMonitor.h"

#include <QSignalSpy>

using namespace deskflow::gui;
void NetworkMonitorTests::testVirtualInterface()
{
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("vboxnet0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("vboXnet0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("vmnet0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("docker-bridge")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("virbr0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("veth0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("br-0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("tun0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("utun0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("awdl0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("p2p0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("llw0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("anpi5")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("tap1")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("bridge100")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("br0")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("utun7")));
  QVERIFY(NetworkMonitor::isVirtualInterface(QStringLiteral("docker0")));

  QVERIFY(!NetworkMonitor::isVirtualInterface(QStringLiteral("en0")));
  QVERIFY(!NetworkMonitor::isVirtualInterface(QStringLiteral("eth0")));
  QVERIFY(!NetworkMonitor::isVirtualInterface(QStringLiteral("enp0s0f")));
  QVERIFY(!NetworkMonitor::isVirtualInterface(QStringLiteral("wifi")));
  QVERIFY(!NetworkMonitor::isVirtualInterface(QStringLiteral("wlan0")));
}

void NetworkMonitorTests::primaryAddress()
{
  QVERIFY(NetworkMonitor::primaryAddress({}).isEmpty());
  QList<QNetworkInterface> excluded;
  for (const auto &iface : QNetworkInterface::allInterfaces()) {
    if (iface.flags().testFlag(QNetworkInterface::IsLoopBack) ||
        iface.flags().testFlag(QNetworkInterface::IsPointToPoint) || NetworkMonitor::isVirtualInterface(iface.name())) {
      QVERIFY(!NetworkMonitor::isLanInterface(iface));
      excluded.append(iface);
    }
  }
  QVERIFY(NetworkMonitor::primaryAddress(excluded).isEmpty());
  const auto primary = NetworkMonitor::primaryAddress();
  if (!primary.isEmpty()) {
    const QHostAddress ip(primary);
    QCOMPARE(ip.protocol(), QAbstractSocket::IPv4Protocol);
    QVERIFY(!ip.isLoopback());
    QVERIFY(!ip.isLinkLocal());
  }
}
QTEST_MAIN(NetworkMonitorTests)
