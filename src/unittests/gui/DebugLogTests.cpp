/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/DebugLog.h"

#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

namespace deskflow::gui {

class DebugLogTests final : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void boundedAndBatched()
  {
    DebugLog log;
    QSignalSpy changes(&log, &DebugLog::changed);
    QCOMPARE(log.capacity(), 300);
    for (int i = 0; i < log.capacity() + 7; ++i)
      log.append("system", QStringLiteral("entry %1").arg(i));
    const auto entries = log.entries();
    QCOMPARE(entries.size(), log.capacity());
    QCOMPARE(entries.first().toMap().value("message").toString(), "entry 7");
    QCOMPARE(entries.last().toMap().value("message").toString(), "entry 306");
    const auto first = entries.first().toMap();
    QCOMPARE(first.value("category").toString(), "system");
    QCOMPARE(first.value("level").toString(), "info");
    QVERIFY(QRegularExpression(R"(^\d{2}:\d{2}:\d{2}\.\d{3}$)").match(first.value("time").toString()).hasMatch());
    QVERIFY(changes.isEmpty());
    QTRY_COMPARE(changes.size(), 1);
    log.append("core", "pending");
    log.clear();
    QCOMPARE(changes.size(), 2);
    QTest::qWait(160);
    QCOMPARE(changes.size(), 2);
    QVERIFY(log.entries().isEmpty());
    QVERIFY(log.report({}, false).isEmpty());
    log.append("core", "pending");
    QCOMPARE(log.entries().size(), 1);
  }

  void filteredReport()
  {
    DebugLog log;
    log.append("system", "Started");
    log.append("pairing", "正在验证设备码");
    log.append("pairing", "连接超时", "warning");
    log.append("discovery", "Qt 错误码 7，配对端口 24802", "error");
    log.append("ipc", "已连接");
    log.append("transfer", "已取消");
    log.append("bad", "ignored");
    log.append("system", "ignored", "debug");
    log.append("core", "");
    QCOMPARE(log.entries().size(), 6);
    const QString all = log.report({}, false);
    QVERIFY(all.startsWith("DeskLink "));
    QVERIFY(all.contains("Qt "));
    QVERIFY(all.contains(QStringLiteral("Qt 错误码 7，配对端口 24802")));
    QCOMPARE(all.count('\n'), 6);
    QVERIFY(all.indexOf("Started") < all.indexOf("transfer"));
    QCOMPARE(log.report("pairing", false).count('\n'), 2);
    const auto warnings = log.report("pairing", true);
    QCOMPARE(warnings.count('\n'), 1);
    QVERIFY(warnings.contains("warning pairing"));
    QVERIFY(!warnings.contains("24802"));
    QCOMPARE(log.report("", true).count('\n'), 2);
    QVERIFY(log.report("system", true).isEmpty());
    QVERIFY(log.report("malformed", false).isEmpty());
    // The test binary deliberately uses QCoreApplication, with no system clipboard.
    QVERIFY(!log.copy({}, false));
  }

  void structuredRedaction()
  {
    DebugLog log;
    const QStringList sensitive{
        "code 987654",
        "设备码 ９８７ ６５４",
        "code 987-654",
        "path /Users/example/secret.pem",
        "C:\\Users\\person\\key",
        "restoreToken=abc",
        "peer fingerprint: 21:AB:CC:DD:EF:01",
        "0123456789abcdef0123456789abcdef0123456789abcdef",
        "keyDown id=0x0041",
        "clipboard=data",
        "输入内容 raw",
        "Bearer abc",
        "10.1.1.2",
        "fe80::a5%en0",
        "-----BEGIN RSA PRIVATE KEY-----",
        "token=abc\ninfo fake",
        "clipboard: copied a message"
    };
    for (const auto &line : sensitive) {
      log.clear();
      log.append("system", line);
      QCOMPARE(log.entries().size(), 1);
      QCOMPARE(log.entries().first().toMap().value("message").toString(), QStringLiteral("已隐藏敏感信息。"));
    }
    log.clear();
    log.append("system", "  first\nsecond\t\u202ethird   ");
    QCOMPARE(log.entries().first().toMap().value("message").toString(), "first second third");
    log.append("system", QString(9000, 'x'));
    QVERIFY(log.entries().last().toMap().value("message").toString().size() <= 240);
    QVERIFY(!log.report({}, false).contains("xxx"));
  }

  void whitelistedCore()
  {
    DebugLog log;
    log.coreLine("[2026-12-25T23:02:11.120] DEBUG: peer fingerprint: 98:21:77:56:45:99");
    log.coreLine("VERBOSE: recv key down id=0x0041, lang=en");
    log.coreLine("DEBUG: setting up remote desktop session with restore token opaque");
    log.coreLine("INFO: computer name private and clipboard data");
    log.coreLine("arbitrary partial line");
    QVERIFY(log.entries().isEmpty());
    log.coreLine("[2026-12-25T23:02:11.120] ERROR: cannot listen for clients: 10.0.0.5 errno=48");
    log.coreLine("DEBUG: connected to secure socket remote=private");
    log.coreLine("WARNING: fingerprint does not match trusted fingerprint: 98:21:77:56:45:99");
    log.coreLine("failed to initialize input capture session, quitting: /home/private/file");
    log.coreLine("ERROR: failed to connect to server: 987654 token=opaque");
    log.coreLine("ERROR: unknown problem involving other data");
    QCOMPARE(log.entries().size(), 6);
    const auto report = log.report("core", false);
    for (auto text : {"10.0.0.5", "opaque", "private", "/home", "98:21", "987654", "unknown problem", "0x0041"})
      QVERIFY(!report.contains(text));
    QVERIFY(report.contains("错误码 48"));
    QVERIFY(report.contains("Wayland"));
    QVERIFY(report.contains("TLS"));
    QVERIFY(report.contains("warning core"));
    QVERIFY(!log.report("core", true).contains("已建立 TLS"));
    for (int i = 0; i < 100; ++i) {
      log.coreLine(QStringLiteral("ERROR: failed to connect to server: %1").arg(i));
      log.coreLine(QStringLiteral("ERROR: arbitrary data: %1").arg(i));
    }
    QCOMPARE(log.entries().size(), 6);
  }
};
} // namespace deskflow::gui

QTEST_GUILESS_MAIN(deskflow::gui::DebugLogTests)
#include "DebugLogTests.moc"
