/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QQmlApplicationEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

// Exercise the real main window without opening a network listener or
// touching the system clipboard. The log records the requested copy filter.
class DebugUiProbe : public QQmlPropertyMap
{
  Q_OBJECT

public:
  DebugUiProbe() : QQmlPropertyMap(this, nullptr)
  {
    insert(
        {{"debugLog", QVariant::fromValue(static_cast<QObject *>(this))},
         {"capacity", 60},
         {"entries", QVariantList{}},
         {"theme", "light"},
         {"localName", "desktop"},
         {"addresses", ""},
         {"host", ""},
         {"running", false},
         {"connected", false},
         {"server", false},
         {"indicators", false},
         {"status", ""},
         {"error", ""},
         {"deviceCode", ""},
         {"pairingError", ""},
         {"fingerprint", ""},
         {"visibleToPeers", false},
         {"clients", QStringList{}},
         {"history", QStringList{"history entry"}},
         {"devices", QVariantList{}},
         {"nearby", QVariantList{}},
         {"transfers", QVariantMap{{"pending", false}}},
         {"clipboard", QVariantMap{{"enabled", false}}},
         {"workspaces", QVariantMap{{"currentName", ""}}}}
    );
  }

  Q_INVOKABLE int indicatorColor(const QString &) const
  {
    return 0;
  }
  Q_INVOKABLE bool pair(const QString &, int, const QString &)
  {
    insert("pairingError", QStringLiteral("无法联系对方。请检查网络权限、防火墙规则和双方是否处于允许互访的局域网。"));
    return false;
  }
  Q_INVOKABLE void clear()
  {
    insert("entries", QVariantList{});
  }
  Q_INVOKABLE void diagnose()
  {
    ++diagnosticRequests;
  }
  Q_INVOKABLE bool copy(const QString &category, bool problems)
  {
    copiedCategory = category;
    copiedProblems = problems;
    ++copies;
    return allowCopy;
  }

  int diagnosticRequests = 0;
  int copies = 0;
  bool copiedProblems = false;
  bool allowCopy = true;
  QString copiedCategory;

Q_SIGNALS:
  void showIndicator(const QString &name, int number);
};

class QuickDebugUiTests : public QObject
{
  Q_OBJECT

  static QVariantMap event(int index, const QString &category, const QString &level)
  {
    return {
        {"time", QString("11:50:23.%1").arg(index, 3, 10, QChar('0'))},
        {"level", level},
        {"category", category},
        {"message", QStringLiteral("event %1").arg(index)}
    };
  }

  static void click(QQuickWindow *window, const QString &name)
  {
    auto *item = window->findChild<QQuickItem *>(name);
    QVERIFY(item);
    QTRY_VERIFY(item->isVisible() && item->isEnabled());
    QSignalSpy frame(window, &QQuickWindow::frameSwapped);
    window->update();
    QTRY_VERIFY(!frame.isEmpty());
    QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(item->boundingRect().center()).toPoint());
  }

private Q_SLOTS:
  void connectionReminders()
  {
    DebugUiProbe backend;
    const QString firewallStatus = QStringLiteral("正在使用防火墙。");
    const QString keyboardStatus = QStringLiteral("等待键盘输入。");
    const QString firewallHint = QStringLiteral("入站连接可能受限，请检查局域网规则。");
    const QString keyboardHint = QStringLiteral("未能读取键盘状态，请检查权限。");
    backend.insert(
        {{"firewallStatus", firewallStatus},
         {"keyboardStatus", keyboardStatus},
         {"firewallHint", ""},
         {"keyboardHint", ""},
         {"status", "listening"},
         {"running", true},
         {"server", true}}
    );
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
    engine.load(QUrl("qrc:/deskflow/qml/Main.qml"));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    const auto find = [window](const QString &name) { return window->findChild<QQuickItem *>(name); };
    auto *card = find("connectionReminder");
    auto *firewall = find("deviceFirewallHint");
    auto *keyboard = find("deviceKeyboardHint");
    auto *status = find("connectionStatus");
    QVERIFY(card && firewall && keyboard && status);
    QVERIFY(!card->isVisible());
    backend.insert("firewallHint", firewallHint);
    QTRY_VERIFY(card->isVisible() && firewall->isVisible());
    QCOMPARE(firewall->property("text").toString(), firewallHint);
    QVERIFY(!keyboard->isVisible());
    QCOMPARE(status->property("text").toString(), "listening");

    backend.insert("keyboardHint", keyboardHint);
    backend.insert("theme", "dark");
    window->resize(360, 700);
    QVERIFY(window->setProperty("page", "devices"));
    QTRY_VERIFY(card->isVisible() && keyboard->isVisible());
    QCOMPARE(keyboard->property("text").toString(), keyboardHint);
    QTRY_VERIFY(card->width() > 0 && card->width() <= window->width());
    QVERIFY(!window->grabWindow().isNull());
    click(window, "diagnoseReminder");
    QTRY_COMPARE(window->property("page").toString(), "diagnostics");
    QVERIFY(!card->isVisible());
    for (const auto *name : {"firewallStatus", "firewallHint", "keyboardStatus", "keyboardHint"}) {
      const auto *field = find(name);
      QVERIFY(field && field->isVisible());
      QCOMPARE(field->property("text"), backend.value(name));
    }
    click(window, "refreshDiagnostics");
    QCOMPARE(backend.diagnosticRequests, 1);
    QVERIFY(find("openDebugLog") && find("openDebugLog")->isEnabled());
    backend.insert("firewallHint", "");
    QVERIFY(!find("firewallHint")->isVisible());
    QVERIFY(find("firewallStatus")->isVisible());
    QVERIFY(window->setProperty("page", "discover"));
    QTRY_VERIFY(card->isVisible() && keyboard->isVisible() && !firewall->isVisible());
    backend.insert("keyboardHint", "");
    QTRY_VERIFY(!card->isVisible());
    QCOMPARE(warnings.size(), 0);
    window->close();
  }

  void narrowPairingFailure()
  {
    DebugUiProbe backend;
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
    engine.load(QUrl("qrc:/deskflow/qml/Main.qml"));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    window->resize(360, 540);
    QTRY_VERIFY(window->isExposed());
    const auto *help = window->findChild<QQuickItem *>("deviceDiscoveryHelp");
    QVERIFY(help && help->isVisible());
    QVERIFY(help->property("text").toString().contains("AP"));
    click(window, "manualConnect");
    auto *address = window->findChild<QQuickItem *>("manualAddress");
    QVERIFY(address);
    address->setProperty("text", "test.invalid");
    click(window, "manualPair");
    auto *input = window->findChild<QQuickItem *>("pairingCode");
    auto *pairing = window->findChild<QObject *>("pairingSheet");
    auto *debug = window->findChild<QObject *>("debugLogSheet");
    QVERIFY(input && pairing && debug);
    QTRY_VERIFY(input->hasActiveFocus());
    input->setProperty("text", "123456");
    click(window, "pairingDebug");
    QTRY_VERIFY(debug->property("opened").toBool());
    QVERIFY(pairing->property("opened").toBool());
    QVERIFY(pairing->property("height").toInt() <= window->height());
    click(window, "closeDebugLog");
    QTRY_VERIFY(!debug->property("visible").toBool());
    QVERIFY(pairing->property("opened").toBool());
    QCOMPARE(pairing->property("feedback"), backend.value("pairingError"));
    QCOMPARE(warnings.size(), 0);
    window->close();
  }

  void debugLog()
  {
    DebugUiProbe backend;
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
    engine.load(QUrl("qrc:/deskflow/qml/Main.qml"));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    window->requestActivate();
    QTRY_VERIFY(window->isActive());
    auto *panel = window->findChild<QObject *>("debugLogSheet");
    auto *list = window->findChild<QQuickItem *>("debugEntries");
    auto *empty = window->findChild<QQuickItem *>("debugEmpty");
    auto *copy = window->findChild<QQuickItem *>("debugCopy");
    auto *category = window->findChild<QQuickItem *>("debugCategory");
    auto *notice = window->findChild<QQuickItem *>("debugNotice");
    QVERIFY(panel && list && empty && copy && category && notice);
    QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(panel->property("opened").toBool());
    QVERIFY(empty->isVisible());
    QVERIFY(!copy->isEnabled());
    QCOMPARE(window->property("page").toString(), "discover");

    QVariantList entries;
    for (int i = 0; i < 57; ++i)
      entries.append(event(i, "core", "info"));
    entries << event(57, "pairing", "info") << event(58, "ipc", "error") << event(59, "pairing", "warning");
    backend.insert("entries", entries);
    QTRY_COMPARE(list->property("count").toInt(), 60);
    QTRY_VERIFY(list->property("atYEnd").toBool());
    click(window, "debugFollow");
    QVERIFY(!panel->property("following").toBool());
    list->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Home);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    entries.removeFirst();
    entries.append(event(60, "system", "error"));
    backend.insert("entries", entries);
    QCoreApplication::processEvents();
    QVERIFY(!list->property("atYEnd").toBool());
    click(window, "debugProblems");
    QTRY_COMPARE(list->property("count").toInt(), 3);
    QVERIFY(!panel->property("following").toBool());
    QVERIFY(category->setProperty("currentIndex", 2));
    QTRY_VERIFY(empty->isVisible());
    QVERIFY(!copy->isEnabled());
    QVERIFY(category->setProperty("currentIndex", 3));
    QTRY_COMPARE(list->property("count").toInt(), 1);
    click(window, "debugCopy");
    QCOMPARE(backend.copies, 1);
    QCOMPARE(backend.copiedCategory, "pairing");
    QVERIFY(backend.copiedProblems);
    QVERIFY(!notice->property("text").toString().isEmpty());

    for (const int width : {640, 380, 1010}) {
      window->resize(width, 540);
      backend.insert("theme", width == 1010 ? "light" : "dark");
      QCoreApplication::processEvents();
      QVERIFY(!window->grabWindow().isNull());
      QVERIFY(panel->property("width").toInt() <= width);
    }
    click(window, "debugFollow");
    QVERIFY(panel->property("following").toBool());
    QVERIFY(category->setProperty("currentIndex", 0));
    click(window, "debugProblems");
    QTRY_COMPARE(list->property("count").toInt(), 60);
    backend.allowCopy = false;
    click(window, "debugCopy");
    QCOMPARE(backend.copies, 2);
    QVERIFY(backend.copiedCategory.isEmpty());
    QVERIFY(!backend.copiedProblems);
    QVERIFY(panel->property("copyFailed").toBool());
    click(window, "debugClear");
    QTRY_VERIFY(empty->isVisible());
    QVERIFY(!copy->isEnabled());
    QCOMPARE(backend.value("history").toStringList().size(), 1);
    click(window, "closeDebugLog");
    QTRY_VERIFY(!panel->property("visible").toBool());
    QVERIFY(window->setProperty("page", "diagnostics"));
    const auto *help = window->findChild<QQuickItem *>("lanTroubleshooting");
    QVERIFY(help && help->isVisible());
    QVERIFY(help->property("text").toString().contains("DeskLink"));
    click(window, "openDebugLog");
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(warnings.size(), 0);
    window->close();
  }
};

QTEST_MAIN(QuickDebugUiTests)
#include "QuickDebugUiTests.moc"
