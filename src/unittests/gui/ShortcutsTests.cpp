/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "arch/Arch.h"
#include "base/EventQueue.h"
#include "base/Log.h"
#include "common/Settings.h"
#include "gui/config/ServerConfig.h"
#include "gui/quick/Shortcuts.h"
#include "server/Config.h"
#include "server/Server.h"

#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sstream>

using deskflow::gui::Shortcuts;
using deskflow::server::Config;

static void parse(const ServerConfig &layout, Config &core)
{
  QString text;
  QTextStream stream(&text);
  stream << layout;
  std::istringstream input(text.toStdString());
  input >> core;
}

class ShortcutsTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase()
  {
    m_arch.init();
    QVERIFY(m_dir.isValid());
    qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    qputenv("XDG_STATE_HOME", m_dir.path().toUtf8());
    Settings::setSettingsFile(m_dir.filePath("keys.conf"));
    Settings::setStateFile(m_dir.filePath("keys.state"));
  }

  void init()
  {
    Settings::proxy().clear();
    Settings::setValue(Settings::Core::ComputerName, "local");
    ServerConfig layout;
    layout.addClient("first");
    layout.addClient("second");
    layout.commit();
  }

  void targetedKeysDoNotSwitch()
  {
    ServerConfig layout;
    Shortcuts editor(layout);
    QCOMPARE(editor.devices(), QStringList({"first", "second"}));
    QVERIFY(editor.saveShortcut(-1, "Control+Super+1", "switch", "first"));
    QVERIFY(editor.saveShortcut(-1, "Control+Alt+Right", "next", "second"));
    QVERIFY(editor.saveShortcut(-1, "Control+Alt+Left", "back", "first"));
    QVERIFY(editor.saveShortcut(-1, "Control+Shift+r", "refresh", "second"));
    QVERIFY(editor.saveShortcut(-1, "Control+Shift+Space", "play", "first"));
    QVERIFY(editor.saveShortcut(-1, "Shift+F9", "mute", "second"));
    Config core(nullptr);
    parse(ServerConfig(), core);
    auto *filter = core.getInputFilter();
    QCOMPARE(filter->getNumRules(), 6u);
    QCOMPARE(filter->getRule(0).getAction(true, 0).format(), "switchToScreen(first)");
    const auto &rule = filter->getRule(1);
    QVERIFY(filter->getRule(0).matchesShortcut("first", "switch"));
    QVERIFY(!filter->getRule(0).matchesShortcut("second", "switch"));
    QVERIFY(rule.matchesShortcut("second", "next"));
    QVERIFY(!rule.matchesShortcut("first", "next"));
    QVERIFY(!rule.matchesShortcut("second", "back"));
    QVERIFY(!rule.matchesShortcut("*", "next"));
    for (const bool pressed : {true, false}) {
      QCOMPARE(rule.getNumActions(pressed), 1u);
      const auto *stroke = dynamic_cast<const InputFilter::KeystrokeAction *>(&rule.getAction(pressed, 0));
      QVERIFY(stroke);
      QCOMPARE(stroke->isOnPress(), pressed);
      QCOMPARE(stroke->getInfo()->m_key, kKeyPageDown);
      const auto *targets = stroke->getInfo()->m_computers.c_str();
      QVERIFY(IKeyState::KeyInfo::contains(targets, "second"));
      QVERIFY(!IKeyState::KeyInfo::contains(targets, "first"));
      QVERIFY(!IKeyState::KeyInfo::contains(targets, "local"));
    }
  }

  void tryOnlySavedActions()
  {
    ServerConfig layout;
    Shortcuts editor(layout);
    QVERIFY(editor.saveShortcut(-1, "Control+Shift+1", "next", "second"));
    QVERIFY(editor.saveShortcut(-1, "Control+Shift+2", "switch", "first"));
    EventQueue events;
    Config core(&events);
    parse(layout, core);
    auto *filter = core.getInputFilter();
    QList<EventTypes> received;
    for (auto type : {EventTypes::KeyStateKeyDown, EventTypes::KeyStateKeyUp, EventTypes::ServerSwitchToComputer}) {
      events.addHandler(type, filter, [&](const Event &e) {
        received << e.getType();
        if (e.getType() == EventTypes::ServerSwitchToComputer) {
          const auto *target = static_cast<const Server::SwitchToComputerInfo *>(e.getData());
          QVERIFY(target);
          QCOMPARE(target->m_computer, "first");
          return;
        }
        const auto *key = static_cast<const IKeyState::KeyInfo *>(e.getData());
        QVERIFY(key);
        QCOMPARE(key->m_key, kKeyPageDown);
        QCOMPARE(key->m_computers, ":second:");
      });
    }
    QVERIFY(!filter->tryShortcut("first", "next"));
    QVERIFY(!filter->tryShortcut("second", "switch"));
    QVERIFY(!filter->tryShortcut("second", "mute"));
    QVERIFY(!filter->tryShortcut("second", "keystroke"));
    QVERIFY(received.isEmpty());
    QVERIFY(filter->tryShortcut("second", "next"));
    QCOMPARE(received, QList<EventTypes>({EventTypes::KeyStateKeyDown, EventTypes::KeyStateKeyUp}));
    received.clear();
    QVERIFY(filter->tryShortcut("first", "switch"));
    QCOMPARE(received, QList<EventTypes>{EventTypes::ServerSwitchToComputer});
    auto &rule = filter->getRule(0);
    rule.adoptAction(new InputFilter::SwitchToComputerAction(&events, "first"), true);
    QVERIFY(!rule.matchesShortcut("second", "next"));
  }

  void switchedEventOwnsName()
  {
    Event switched(EventTypes::ServerComputerSwitched, this, new Server::SwitchToComputerInfo("second"));
    auto *info = dynamic_cast<Server::SwitchToComputerInfo *>(switched.getDataObject());
    QVERIFY(info);
    QCOMPARE(info->m_computer, "second");
    Event::deleteData(switched);
  }

  void conflictsAndRetention()
  {
    ServerConfig layout;
    Shortcuts editor(layout);
    QSignalSpy applied(&editor, &Shortcuts::applied);
    QVERIFY(editor.saveShortcut(-1, "Control+Shift+4", "switch", "local"));
    QVERIFY(!editor.saveShortcut(-1, "Shift+Control+4", "next", "first"));
    QVERIFY(!editor.saveShortcut(-1, "F1", "switch", "local"));
    QVERIFY(!editor.saveShortcut(-1, "Control+z", "next", "local"));
    QVERIFY(!editor.saveShortcut(-1, "Control+z", "next", "*"));
    QVERIFY(!editor.saveShortcut(-1, "Control+z", "next", "first:second"));
    QVERIFY(!editor.saveShortcut(-1, "Control+z", "unknown", "first"));
    QVERIFY(!editor.saveShortcut(-1, "Control+z) = restartServer(", "next", "first"));
    QVERIFY(!editor.removeShortcut(1));
    QCOMPARE(applied.size(), 1);

    Settings::setValue(Settings::Core::ComputerName, "new-local");
    layout.updateServerName();
    layout.commit();
    Config core(nullptr);
    parse(ServerConfig(), core);
    QCOMPARE(core.getInputFilter()->getRule(0).getAction(true, 0).format(), "switchToScreen(new-local)");

    QVERIFY(editor.saveShortcut(0, "Alt+1", "next", "first"));
    QCOMPARE(editor.rows().first().toMap().value("action").toString(), "next");
    QVERIFY(editor.removeShortcut(0));
    const ServerConfig restored;
    QVERIFY(restored.hotkeys().isEmpty());
    QCOMPARE(applied.size(), 3);
  }

  void mapping()
  {
    ServerConfig layout;
    Shortcuts editor(layout);
    const QStringList native{"super", "ctrl", "alt"};
    const QStringList adapted{"ctrl", "super", "alt"};
    QCOMPARE(editor.mapping("first"), native);
    QVERIFY(editor.setMapping("first", adapted));
    QVERIFY(!editor.setMapping("second", {"alt", "no", "ctrl"}));
    QVERIFY(!editor.setMapping("local", native));
    ServerConfig restored;
    Shortcuts loaded(restored);
    QCOMPARE(loaded.mapping("first"), adapted);
    QCOMPARE(loaded.mapping("second"), native);
    Config core(nullptr);
    parse(restored, core);
    QCOMPARE(core.getOptions("first")->at(kOptionModifierMapForSuper), kKeyModifierIDControl);
    QCOMPARE(core.getOptions("first")->at(kOptionModifierMapForControl), kKeyModifierIDSuper);
    QCOMPARE(core.getOptions("second")->at(kOptionModifierMapForControl), kKeyModifierIDControl);

    Settings::setValue(Settings::Server::ExternalConfig, true);
    QVERIFY(!loaded.setMapping("first", native));
    QVERIFY(!loaded.saveShortcut(-1, "Control+F12", "switch", "first"));
    QCOMPARE(loaded.mapping("first"), adapted);
  }

  void editor()
  {
    ServerConfig layout;
    Shortcuts editor(layout);
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"shortcutsModel", QVariant::fromValue(&editor)}});
    engine.loadData(
        R"(
        import QtQuick
        import QtQuick.Controls.Basic
        ApplicationWindow {
            id: view
            required property var shortcutsModel
            width: 720
            height: 690
            visible: true
            ShortcutsPage {
                width: parent.width
                backend: ({shortcuts: view.shortcutsModel, localName: "local", running: false})
            }
        })",
        QUrl("qrc:/deskflow/qml/ShortcutEditorTest.qml")
    );
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    auto *add = window->findChild<QQuickItem *>("newShortcut");
    auto *capture = window->findChild<QQuickItem *>("shortcutCapture");
    auto *save = window->findChild<QQuickItem *>("saveShortcut");
    QVERIFY(add && capture && save);
    const auto click = [window](QQuickItem *item) {
      QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(item->boundingRect().center()).toPoint());
    };
    click(add);
    QTRY_VERIFY(capture->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_5, Qt::ShiftModifier | Qt::ControlModifier);
    click(save);
    QTRY_COMPARE(editor.rows().size(), 1);
    const auto row = editor.rows().first().toMap();
    QCOMPARE(row["action"].toString(), "switch");
    QCOMPARE(row["target"].toString(), "first");
    QCOMPARE(row["combo"].toString(), editor.capture(Qt::Key_5, Qt::ShiftModifier | Qt::ControlModifier));
    QCOMPARE(warnings.size(), 0);
  }

private:
  Arch m_arch;
  Log m_log;
  QTemporaryDir m_dir;
};

QTEST_MAIN(ShortcutsTests)
#include "ShortcutsTests.moc"
