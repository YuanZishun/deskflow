/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/QuickController.h"
#include "gui/quick/QuickWindow.h"
#ifdef Q_OS_MACOS
#include "gui/quick/MacQuickProfile.h"
#endif

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace deskflow::gui;

class QuickControllerTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase()
  {
    QVERIFY(m_dir.isValid());
    qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    qputenv("XDG_STATE_HOME", m_dir.path().toUtf8());
    Settings::setSettingsFile(m_dir.filePath("quick.conf"));
    Settings::setStateFile(m_dir.filePath("quick.state"));
    Settings::setValue(Settings::Core::ComputerName, "local");
  }

  void addresses()
  {
    for (const auto &input : {"studio-pc", "pc.office.local", "192.168.1.10", "::1", "fe80::1%en0"})
      QVERIFY2(QuickController::validAddress(input), input);
    for (const auto &input :
         {"", "0.0.0.0", "999.1.2.3", "12.1", "pc:abc", "a..b", "-pc", "a,b", "a b", "http://pc", "224.0.0.1",
          "fe80::1"})
      QVERIFY2(!QuickController::validAddress(input), input);
  }

#ifdef Q_OS_MACOS
  void macProfileSelection()
  {
    const auto package = m_dir.filePath("Deskflow-Quick");
    const auto executable = package + "/Deskflow.app/Contents/MacOS";
    const auto data = m_dir.filePath("Application Support");
    const auto standard = data + "/Deskflow Quick";
    const auto previous = package + "/TestProfile";
    QCOMPARE(macQuickProfilePath(executable, data), standard);
    QVERIFY(QDir().mkpath(previous + "/config/Deskflow"));
    QCOMPARE(macQuickProfilePath(executable, data), standard);
    QFile config(previous + "/config/Deskflow/Deskflow.conf");
    QVERIFY(config.open(QIODevice::WriteOnly));
    config.close();
    const auto owner = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
    QVERIFY(QFile::setPermissions(previous, owner));
    QCOMPARE(macQuickProfilePath(executable, data), previous);
    QCOMPARE(macQuickProfilePath("/Applications/DeskLink.app/Contents/MacOS", data), standard);
    QCOMPARE(macQuickProfilePath("/Applications/Deskflow.app/Contents/MacOS", data), standard);
    QVERIFY(QFile::setPermissions(previous, owner | QFile::WriteGroup));
    QCOMPARE(macQuickProfilePath(executable, data), standard);
  }
#endif

  void secureDefaults()
  {
    QuickController controller;
    QVERIFY(!controller.startClient("bad address"));
    QVERIFY(!controller.running());
    QVERIFY(!controller.connected());
    QVERIFY(!controller.property("error").toString().isEmpty());
    Settings::setValue(Settings::Security::CheckPeers, false);
    QVERIFY(!controller.startClient("workstation.local"));
    QVERIFY(!controller.startServer());
    QVERIFY(!controller.running());
    QVERIFY(controller.host().isEmpty());
    Settings::setValue(Settings::Security::CheckPeers, true);
    QVERIFY(!controller.renameComputer("bad/name"));
    QVERIFY(controller.renameComputer("desk-local"));
    QCOMPARE(controller.localName(), "desk-local");
    controller.setTheme("dark");
    controller.setTheme("invalid");
    QCOMPARE(controller.theme(), "dark");
    controller.stop();
    controller.shutdown();
    QVERIFY(!controller.startServer());
  }

  void repeatedPairingFailuresAreReported()
  {
    QuickController controller;
    QSignalSpy failures(&controller, &QuickController::pairingFailed);
    for (int attempt = 1; attempt <= 2; ++attempt) {
      QVERIFY(!controller.pair("not a host", 24802, "123456"));
      QCOMPARE(failures.size(), attempt);
      QVERIFY(!controller.pairing());
      QVERIFY(!controller.pairingError().isEmpty());
      QVERIFY(!controller.pairingError().contains("123456"));
    }
    QVERIFY(!controller.preferLocalKeyboard("192.0.2.5"));
    auto *log = qobject_cast<DebugLog *>(controller.debugLog());
    QVERIFY(log);
    const auto entries = log->entries();
    QVERIFY(!entries.isEmpty());
    QVERIFY(std::ranges::any_of(entries, [](const QVariant &item) {
      const auto row = item.toMap();
      return row["category"] == "pairing" && row["level"] == "error";
    }));
    for (const auto &item : entries) {
      const auto text = item.toMap().value("message").toString();
      QVERIFY(!text.contains("123456"));
      QVERIFY(!text.contains("not a host"));
    }
    log->clear();
    QVERIFY(log->entries().isEmpty());
    QVERIFY(!controller.history().isEmpty());
  }

  void window()
  {
    QuickController controller;
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    auto *window = loadQuickWindow(engine, controller);
    QVERIFY(window);
    QCOMPARE(window->property("page").toString(), "discover");
    QVERIFY(window->findChild<QObject *>("manualConnect"));
    QVERIFY(window->findChild<QObject *>("startServer"));
    auto *quick = qobject_cast<QQuickWindow *>(window);
    QVERIFY(quick);
    QTRY_VERIFY(window->isExposed());
    for (const auto &page :
         {"discover", "devices", "settings", "diagnostics", "layout", "spaces", "keys", "clipboard", "send"}) {
      QVERIFY(window->setProperty("page", page));
      for (const auto width : {1010, 640, 380}) {
        window->resize(width, 690);
        controller.setTheme(width == 640 ? "dark" : "light");
        QTest::qWait(160);
        const auto image = quick->grabWindow();
        QVERIFY(!image.isNull());
        if (const auto out = qEnvironmentVariable("DESKFLOW_TEST_IMAGES"); !out.isEmpty())
          QVERIFY(image.save(QString("%1/%2-%3.png").arg(out, page).arg(width)));
      }
    }
    QCOMPARE(warnings.size(), 0);
    window->close();
  }

  void threeComputerProfile()
  {
    Settings::setValue(Settings::Core::ComputerName, "MacBook-Pro");
    ServerConfig config;
    config.addClient("Studio-PC");
    config.addClient("ThinkPad-X1");
    QVERIFY(config.setRightEdge({"Studio-PC", "ThinkPad-X1", 55}));
    config.commit();
    Settings::proxy().sync();

    QuickController controller;
    QCOMPARE(controller.devices().size(), 2);
    QCOMPARE(controller.layout()->property("percent"), 55);
    QVERIFY(!controller.connected());
    QVERIFY(controller.controlTarget().isEmpty());
    controller.setIndicatorColor("Studio-PC", 1);
    QCOMPARE(controller.indicatorColor("Studio-PC"), 1);
    QVERIFY(!controller.sendClipboardText("Studio-PC"));
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    auto *window = qobject_cast<QQuickWindow *>(loadQuickWindow(engine, controller));
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    for (const auto &page : {"layout", "keys", "clipboard", "spaces"}) {
      QVERIFY(window->setProperty("page", page));
      for (const auto width : {1010, 640, 380}) {
        window->resize(width, 688);
        controller.setTheme(width == 640 ? "dark" : "light");
        QTest::qWait(160);
        const auto image = window->grabWindow();
        QVERIFY(!image.isNull());
        if (const auto out = qEnvironmentVariable("DESKFLOW_TEST_IMAGES"); !out.isEmpty())
          QVERIFY(image.save(QString("%1/three-%2-%3.png").arg(out, page).arg(width)));
      }
    }
    QCOMPARE(warnings.size(), 0);
    window->close();
  }

private:
  QTemporaryDir m_dir;
};

QTEST_MAIN(QuickControllerTests)
#include "QuickControllerTests.moc"
