/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/FirewallCheck.h"
#include <QSignalSpy>
#include <QTest>

namespace deskflow::gui {
class FirewallCheckTests final : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void workstation()
  {
    FirewallCheck check;
    check.m_visible = true;
    check.m_corePort = 24800;
    const QString restricted = "Workstation (active)\n  target: default\n  ports: 22/tcp\n  services: mdns\n"
                               "  source-ports: 24802/tcp\n  rich rules:\n"
                               "    rule family=ipv4 source address=192.0.2.1 port port=24802 protocol=tcp accept";
    check.linuxReport(restricted, {"mdns\n  ports: 5353/udp"});
    QVERIFY(check.hint().contains("配对"));
    QVERIFY(!check.hint().contains("键鼠共享"));
    QVERIFY(!check.status().contains("192.0.2.1"));
    check.m_serving = true;
    check.linuxReport(restricted, {"mdns\n  ports: 5353/udp"});
    QVERIFY(check.hint().contains("键鼠共享"));
    check.m_visible = false;
    check.linuxReport(restricted, {});
    QVERIFY(!check.hint().contains("限制配对"));
  }

  void serviceRangeAndCustomPort()
  {
    FirewallCheck check;
    check.m_corePort = 31001;
    check.m_visible = check.m_serving = true;
    const QString zone = "  target: default\n  ports: 24800-24805/tcp 24801/udp";
    check.linuxReport(zone, {});
    QVERIFY(check.hint().contains("键鼠共享"));
    QVERIFY(check.status().contains("31001"));
    check.linuxReport(zone, {"desklink\n  ports: 31001/tcp"});
    QVERIFY(check.hint().isEmpty());
    check.linuxReport("  target: ACCEPT", {});
    QVERIFY(check.hint().isEmpty());
    check.linuxReport("  target: default\n  ports: 24802/tcp 31001/tcp 24801/tcp", {});
    QVERIFY(check.hint().contains("设备发现"));
    check.linuxReport("  target: default\n  ports: 24802/udp 31001/tcp 24801/udp", {});
    QVERIFY(check.hint().contains("配对"));
    check.linuxReport({}, {});
    QVERIFY(check.hint().isEmpty());
    QVERIFY(check.status().contains("无法读取"));
  }

  void macApplicationRules()
  {
    FirewallCheck check;
    const QString allowed = "Incoming connection to /Users/private/app is permitted.";
    const QString blocked = "Incoming connection to /Users/private/core is blocked.";
    check.macApps(allowed, blocked);
    QVERIFY(check.hint().contains("deskflow-core"));
    QVERIFY(!check.hint().contains("private"));
    check.macApps(blocked, allowed);
    QVERIFY(check.hint().contains("DeskLink"));
    check.macApps(allowed, allowed);
    QVERIFY(check.hint().isEmpty());
    check.macApps({}, "app is not part of the firewall");
    QVERIFY(check.status().contains("无法确认"));
    QVERIFY(check.hint().isEmpty());
  }

  void missingTool()
  {
    FirewallCheck check;
    bool finished = false;
    check.query("/nonexistent/desklink-test-tool", {}, [&](bool ok, const QString &data) {
      QVERIFY(!ok);
      QVERIFY(data.isEmpty());
      check.unknown();
      finished = true;
    });
    QTRY_VERIFY(finished);
    QVERIFY(!check.m_process);
    QVERIFY(check.hint().isEmpty());
  }
};
} // namespace deskflow::gui

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  if (argc == 2 && qstrcmp(argv[1], "--check-local") == 0) {
    deskflow::gui::FirewallCheck check;
    QSignalSpy ready(&check, &deskflow::gui::FirewallCheck::changed);
    check.refresh(24800, true, true);
    if (ready.isEmpty() && !ready.wait(20000))
      return 2;
    qInfo().noquote() << check.status() << check.hint();
    return 0;
  }
  deskflow::gui::FirewallCheckTests tests;
  return QTest::qExec(&tests, argc, argv);
}
#include "FirewallCheckTests.moc"
