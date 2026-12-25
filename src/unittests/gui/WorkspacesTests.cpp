/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/Settings.h"
#include "gui/config/ServerConfig.h"
#include "gui/quick/Workspaces.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using deskflow::gui::Workspaces;

class WorkspacesTests : public QObject
{
  Q_OBJECT

  QTemporaryDir m_directory;

private Q_SLOTS:
  void initTestCase()
  {
    QVERIFY(m_directory.isValid());
    qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8());
    qputenv("XDG_STATE_HOME", m_directory.path().toUtf8());
    Settings::setSettingsFile(m_directory.filePath("test.conf"));
    Settings::setStateFile(m_directory.filePath("test.state"));
  }

  void init()
  {
    Settings::proxy().clear();
    Settings::setValue(Settings::Core::ComputerName, "local");
  }

  void restartAndSwitch()
  {
    const auto modifier = Settings::Computer::ModifierMeta.arg("alpha");
    {
      ServerConfig config;
      config.addClient("alpha");
      config.addClient("beta");
      QVERIFY(config.setRightEdge({"alpha", "beta", 55}));
      config.commit();
      Settings::setValue(modifier, "ctrl");
      Settings::setValue(Settings::Client::RemoteHost, "home.local");
      Settings::setValue(Settings::Server::EnableClipboard, false);
      Settings::setValue(Settings::Security::Certificate, "first.pem");
      Settings::setValue("internalConfig/hotkeys/size", 1);
      Settings::setValue("internalConfig/hotkeys/1/keys/size", 1);
      Settings::setValue("internalConfig/hotkeys/1/keys/1/key", int(Qt::Key_F9));
      config = ServerConfig();

      Workspaces spaces(config);
      QVERIFY(spaces.rename(spaces.currentName(), "Home"));
      QVERIFY(spaces.create("Office"));
      QCOMPARE(spaces.currentName(), "Office");
      QCOMPARE(config.rightEdge().percent, 55);
      QVERIFY(config.moveNeighbor(0, 2));
      config.addClient("gamma");
      config.commit();
      Settings::setValue("internalConfig/hotkeys/1/keys/1/key", int(Qt::Key_F10));
      Settings::setValue(modifier, "super");
      Settings::setValue(Settings::Client::RemoteHost, "studio.local");
      Settings::setValue(Settings::Server::EnableClipboard, true);
      Settings::setValue(Settings::Security::Certificate, "second.pem");
      Settings::setValue(Settings::Core::Port, 45670);
      Settings::removeUnknownComputers({"computer_local", "computer_alpha", "computer_beta", "computer_gamma"});
      Settings::save(false);
    }
    // Reload via the normal settings cleanup and migration path.
    Settings::setSettingsFile(m_directory.filePath("other.conf"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    Settings::setSettingsFile(m_directory.filePath("test.conf"));
    ServerConfig config;
    Workspaces spaces(config);
    QSignalSpy applied(&spaces, &Workspaces::applied);
    QCOMPARE(spaces.currentName(), "Office");
    QCOMPARE(spaces.entries().size(), 2);
    QVERIFY2(spaces.activate("Home"), qPrintable(spaces.error()));
    QCOMPARE(config.rightEdge().percent, 55);
    QCOMPARE(config.rightEdge().top, "alpha");
    QCOMPARE(config.rightEdge().bottom, "beta");
    QVERIFY(!Settings::knownComputers().contains("gamma"));
    QCOMPARE(std::as_const(config).hotkeys().first().keySequence().toString(), "F9");
    QCOMPARE(Settings::value(modifier).toString(), "ctrl");
    QCOMPARE(Settings::value(Settings::Client::RemoteHost).toString(), "home.local");
    QVERIFY(!Settings::value(Settings::Server::EnableClipboard).toBool());
    QCOMPARE(Settings::value(Settings::Security::Certificate).toString(), "second.pem");
    QCOMPARE(Settings::value(Settings::Core::Port).toInt(), 45670);
    QVERIFY(spaces.activate("Office"));
    QVERIFY(config.rightEdge().top.isEmpty());
    QVERIFY(Settings::knownComputers().contains("gamma"));
    QCOMPARE(std::as_const(config).hotkeys().first().keySequence().toString(), "F10");
    QCOMPARE(Settings::value(modifier).toString(), "super");
    QCOMPARE(Settings::value(Settings::Client::RemoteHost).toString(), "studio.local");
    QVERIFY(Settings::value(Settings::Server::EnableClipboard).toBool());
    QCOMPARE(applied.count(), 2);
  }

  void displayEnvironments()
  {
    ServerConfig config;
    Workspaces spaces(config);
    const auto home = spaces.currentName();
    QVERIFY(!spaces.automatic());
    QVERIFY(!spaces.bindEnvironment(true));
    const QStringList screens{"serial-test-left", "serial-test-right"};
    spaces.updateScreens(screens);
    QVERIFY(spaces.bindEnvironment(true));
    QVERIFY(spaces.create("Other"));
    spaces.updateScreens({});
    spaces.updateScreens({screens.last(), screens.first()});
    QCOMPARE(spaces.currentName(), "Other");
    QCOMPARE(spaces.matchedName(), home);
    QVERIFY(!spaces.bindEnvironment(true));
    QVERIFY(spaces.rename(home, "Home"));
    QVERIFY(spaces.setAutomatic(true));
    Workspaces restored(config);
    restored.setRunning(true);
    restored.updateScreens(screens);
    QCOMPARE(restored.currentName(), "Other");
    QCOMPARE(restored.matchedName(), "Home");
    restored.setRunning(false);
    restored.updateScreens({});
    restored.updateScreens(screens, false);
    QCOMPARE(restored.currentName(), "Other");
    restored.updateScreens({"unmatched"});
    restored.updateScreens(screens);
    QCOMPARE(restored.currentName(), "Home");
    QVERIFY(restored.bindEnvironment(false));
    QVERIFY(restored.matchedName().isEmpty());
    QFile file(Settings::settingsFile());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(!file.readAll().contains("serial-test"));
  }

  void localNameFollowsComputer()
  {
    ServerConfig config;
    config.addClient("alpha");
    Workspaces spaces(config);
    const auto home = spaces.currentName();
    QVERIFY(spaces.create("Second"));
    Settings::setValue(Settings::Core::ComputerName, "renamed");
    config.updateServerName();
    config.commit();
    Settings::proxy().remove("computer_local");
    QVERIFY(spaces.activate(home));
    QCOMPARE(config.getServerName(), "renamed");
    QVERIFY(config.computerExists("renamed"));
    QVERIFY(!config.computerExists("local"));
    QVERIFY(!Settings::knownComputers().contains("local"));
    QVERIFY(!config.gridNeighbors().isEmpty());
    QVERIFY(spaces.activate("Second"));
    QVERIFY(config.computerExists("renamed"));
  }

  void editAndGuard()
  {
    ServerConfig config;
    Workspaces spaces(config);
    QVERIFY(spaces.rename(spaces.currentName(), "First"));
    QVERIFY(!spaces.create("  "));
    QVERIFY(!spaces.create("first"));
    QVERIFY(spaces.create("Second"));
    QVERIFY(!spaces.remove("Second"));
    QVERIFY(!spaces.rename("Second", "FIRST"));
    QVERIFY(spaces.rename("First", "Home"));
    spaces.setRunning(true);
    QVERIFY(!spaces.activate("Home"));
    QVERIFY(!spaces.remove("Home"));
    QVERIFY(!spaces.create("Third"));
    QVERIFY(!spaces.rename("Second", "Other"));
    spaces.setRunning(false);
    Settings::setValue(Settings::Server::ExternalConfig, true);
    QVERIFY(!spaces.activate("Home"));
    QVERIFY(!spaces.create("Third"));
    QCOMPARE(spaces.currentName(), "Second");
    Settings::setValue(Settings::Server::ExternalConfig, false);
    QVERIFY(spaces.remove("Home"));
    QCOMPARE(spaces.entries().size(), 1);
    QCOMPARE(Workspaces(config).entries().size(), 1);
  }

  void rejectCorruption_data()
  {
    QTest::addColumn<QString>("key");
    QTest::addColumn<QVariant>("value");
    QTest::newRow("security") << Settings::Security::CheckPeers << QVariant(false);
    QTest::newRow("external") << Settings::Server::ExternalConfigFile << QVariant("other.conf");
    QTest::newRow("bounds") << QStringLiteral("internalConfig/screens/size") << QVariant(5000);
    QTest::newRow("bad-action") << QStringLiteral("internalConfig/hotkeys/1/actions/1/type") << QVariant(88);
    QTest::newRow("invalid-edge") << QStringLiteral("internalConfig/rightEdge/percent") << QVariant(99);
  }

  void rejectCorruption()
  {
    QFETCH(QString, key);
    QFETCH(QVariant, value);
    ServerConfig config;
    config.addClient("alpha");
    QVERIFY(config.setRightEdge({"alpha", {}, 20}));
    Workspaces original(config);
    const auto home = original.currentName();
    QVERIFY(original.create("Other"));
    QVERIFY(config.moveNeighbor(0, 2));
    config.commit();
    Settings::setValue(Settings::Client::RemoteHost, "new.local");
    const auto before = config;
    const auto previous = Settings::value(key);
    const QString storage = "quickWorkspacesV1";
    auto state = Settings::value(storage).toMap();
    auto saved = state.value("saved").toMap();
    auto profile = saved.value(home).toMap();
    profile.insert(key, value);
    saved.insert(home, profile);
    state.insert("saved", saved);
    Settings::setValue(storage, state);
    Workspaces spaces(config);
    QSignalSpy applied(&spaces, &Workspaces::applied);
    QVERIFY(!spaces.activate(home));
    QVERIFY(!spaces.error().isEmpty());
    QCOMPARE(spaces.currentName(), "Other");
    QCOMPARE(Settings::value(key), previous);
    QCOMPARE(Settings::value(Settings::Client::RemoteHost).toString(), "new.local");
    QVERIFY(config == before);
    QVERIFY(ServerConfig() == before);
    QCOMPARE(applied.count(), 0);
  }
};

QTEST_MAIN(WorkspacesTests)
#include "WorkspacesTests.moc"
