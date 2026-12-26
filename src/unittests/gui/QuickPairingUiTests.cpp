/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QClipboard>
#include <QInputMethodEvent>
#include <QQmlApplicationEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <optional>

class PairingProbe : public QQmlPropertyMap
{
  Q_OBJECT
  Q_PROPERTY(QString localName MEMBER localName CONSTANT)
  Q_PROPERTY(QString deviceCode MEMBER localCode CONSTANT)
  Q_PROPERTY(bool pairing MEMBER busy NOTIFY changed)
  Q_PROPERTY(QString pairingError MEMBER error NOTIFY changed)

public:
  PairingProbe() : QQmlPropertyMap(this, nullptr)
  {
    // Load the production Main.qml, including its actual manual-address popup.
    insert(
        {{"host", ""},
         {"addresses", ""},
         {"error", ""},
         {"pendingClient", ""},
         {"peerFingerprint", ""},
         {"fingerprint", ""},
         {"status", ""},
         {"theme", "dark"},
         {"controlTarget", ""},
         {"pairingStatus", ""},
         {"running", false},
         {"server", false},
         {"connected", false},
         {"visibleToPeers", true},
         {"discoveryAvailable", false},
         {"indicators", false},
         {"edgeGlow", false},
         {"clients", QStringList{}},
         {"history", QStringList{}},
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
  Q_INVOKABLE bool validAddress(const QString &address) const
  {
    return address == "192.0.2.8";
  }
  Q_INVOKABLE bool preferLocalKeyboard(const QString &) const
  {
    return value("server").toBool();
  }

  QString localName = "desktop";
  QString localCode = "763019";
  QString error;
  QString host;
  int port = 0;
  bool busy = false;
  QStringList codes;
  QString target;
  std::optional<bool> keyboard;
  int stopRequests = 0;
  bool deferStop = false;

  Q_INVOKABLE void stop()
  {
    ++stopRequests;
    if (!deferStop)
      insert("running", false);
  }

  Q_INVOKABLE bool pair(const QString &address, int endpoint, const QString &code)
  {
    host = address;
    port = endpoint;
    codes.append(code);
    error.clear();
    busy = true;
    Q_EMIT changed();
    return true;
  }

  void finish(bool accepted)
  {
    busy = false;
    if (accepted) {
      Q_EMIT paired("notebook", host);
    } else {
      error = "Code expired";
      Q_EMIT pairingFailed(error);
    }
    Q_EMIT changed();
  }

  Q_INVOKABLE bool connectPeer(const QString &address, bool local)
  {
    target = address;
    keyboard = local;
    busy = true;
    Q_EMIT changed();
    return true;
  }

  void finishConnection(bool accepted)
  {
    busy = false;
    Q_EMIT changed();
    Q_EMIT peerConnectionResult(target, accepted, accepted ? QString{} : QStringLiteral("Permission denied"));
  }

Q_SIGNALS:
  void changed();
  void paired(const QString &name, const QString &host);
  void pairingFailed(const QString &error);
  void peerConnectionResult(const QString &host, bool accepted, const QString &message);
  void showIndicator(const QString &name, int number);
};

class QuickPairingUiTests : public QObject
{
  Q_OBJECT

private:
  static void enter(QQuickWindow *window, const QString &digits)
  {
    for (const auto digit : digits)
      QTest::keyClick(window, static_cast<Qt::Key>(digit.unicode()));
  }

  // Repeater delegates belong to the visual tree, outside the QObject parent chain.
  static QQuickItem *findItem(QQuickItem *item, const QString &name)
  {
    if (item->objectName() == name)
      return item;
    for (auto *child : item->childItems()) {
      if (auto *result = findItem(child, name))
        return result;
    }
    return nullptr;
  }

  static void click(QQuickWindow *window, const QString &name)
  {
    auto *item = findItem(window->contentItem(), name);
    QVERIFY(item);
    QTRY_VERIFY(item->isVisible());
    // A new step can be visible before its layout has been polished.
    QSignalSpy frames(window, &QQuickWindow::frameSwapped);
    window->update();
    QTRY_VERIFY(!frames.isEmpty());
    QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(item->boundingRect().center()).toPoint());
  }

private Q_SLOTS:
  void discoveryAndAttribution()
  {
    PairingProbe backend;
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
    engine.load(QUrl("qrc:/deskflow/qml/Main.qml"));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    QCOMPARE(window->title(), "DeskLink");
    auto *help = findItem(window->contentItem(), "deviceDiscoveryHelp");
    auto *action = findItem(window->contentItem(), "emptyDevicesAction");
    QVERIFY(help && action);
    QVERIFY(help->isVisible());
    QVERIFY(!action->isVisible());
    backend.insert(
        "devices",
        QVariantList{QVariantMap{{"name", "remote"}, {"host", "192.0.2.8"}, {"paired", true}, {"online", false}}}
    );
    QTRY_VERIFY(action->isVisible());
    click(window, "emptyDevicesAction");
    QTRY_COMPARE(window->property("page").toString(), "devices");
    QVERIFY(window->setProperty("page", "settings"));
    auto *attribution = findItem(window->contentItem(), "productAttribution");
    QVERIFY(attribution && attribution->isVisible());
    QVERIFY(attribution->property("text").toString().contains("Deskflow"));
    QCOMPARE(warnings.size(), 0);
  }

  void manualPairing_data()
  {
    QTest::addColumn<bool>("useReturn");
    QTest::newRow("return-and-ime") << true;
    QTest::newRow("button-and-paste") << false;
  }

  void manualPairing()
  {
    QFETCH(bool, useReturn);
    if (!useReturn && QGuiApplication::platformName() != "offscreen")
      QSKIP("Paste regression must only touch the offscreen clipboard.");
    PairingProbe backend;
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
    engine.load(QUrl("qrc:/deskflow/qml/Main.qml"));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    window->resize(useReturn ? 380 : 1010, 688);
    QTRY_VERIFY(window->isExposed());
    click(window, "manualConnect");
    auto *address = window->findChild<QQuickItem *>("manualAddress");
    QVERIFY(address);
    QTRY_VERIFY(address->hasActiveFocus());
    address->setProperty("text", "bad address");
    QTest::keyClick(window, Qt::Key_Return);
    auto *message = window->findChild<QQuickItem *>("manualFeedback");
    QVERIFY(message && message->isVisible());
    address->setProperty("text", " 192.0.2.8 ");
    if (useReturn)
      QTest::keyClick(window, Qt::Key_Return);
    else
      click(window, "manualPair");
    auto *input = window->findChild<QQuickItem *>("pairingCode");
    auto *pair = window->findChild<QQuickItem *>("submitPairingCode");
    auto *feedback = window->findChild<QQuickItem *>("pairingFeedback");
    QVERIFY(input && pair && feedback);
    QVERIFY(input->hasActiveFocus());
    QVERIFY(!address->isVisible());
    auto *sheet = window->findChild<QObject *>("pairingSheet");
    QVERIFY(sheet);
    QCOMPARE(sheet->property("name").toString(), "192.0.2.8");
    enter(window, "123");
    QTest::keyClick(window, Qt::Key_Return);
    QVERIFY(!feedback->property("text").toString().isEmpty());
    QVERIFY(backend.codes.isEmpty());
    QVERIFY(QMetaObject::invokeMethod(input, "clear"));
    if (useReturn) {
      QInputMethodEvent preedit(QStringLiteral("０１２"), {});
      QCoreApplication::sendEvent(input, &preedit);
      QVERIFY(backend.codes.isEmpty());
      QInputMethodEvent commit;
      commit.setCommitString(QStringLiteral("０１２ ３４５"));
      QCoreApplication::sendEvent(input, &commit);
    } else {
      QGuiApplication::clipboard()->setText("012-345");
      QVERIFY(QMetaObject::invokeMethod(input, "paste"));
    }
    QTRY_COMPARE(backend.codes, QStringList{"012345"});
    QCOMPARE(backend.host, "192.0.2.8");
    QCOMPARE(backend.port, 24802);
    QVERIFY(!pair->isEnabled());
    QTest::keyClick(window, Qt::Key_Return);
    QCOMPARE(backend.codes.size(), 1);
    for (int i = 0; i < 2; ++i) {
      backend.finish(false);
      QTRY_COMPARE(feedback->property("text").toString(), "Code expired");
      QVERIFY(input->hasActiveFocus());
      QVERIFY(pair->isEnabled());
      if (i == 0)
        QTest::keyClick(window, Qt::Key_Return);
      else
        click(window, "submitPairingCode");
      QCOMPARE(backend.codes.size(), i + 2);
    }
    backend.finish(true);
    QCOMPARE(sheet->property("name").toString(), "notebook");
    auto *connectButton = window->findChild<QQuickItem *>("connectPeer");
    QVERIFY(connectButton);
    QTRY_VERIFY(connectButton->isVisible());
    click(window, "connectPeer");
    QVERIFY(backend.keyboard.has_value());
    QVERIFY(!*backend.keyboard);
    QVERIFY(!connectButton->isEnabled());
    backend.finishConnection(false);
    QTRY_COMPARE(feedback->property("text").toString(), "Permission denied");
    QVERIFY(connectButton->isVisible());
    click(window, "localKeyboard");
    click(window, "connectPeer");
    QVERIFY(*backend.keyboard);
    backend.finishConnection(true);
    QTRY_VERIFY(!connectButton->isVisible());
    QCOMPARE(window->property("page").toString(), "devices");
    QCOMPARE(warnings.size(), 0);
  }

  void controlFeedback()
  {
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.loadData(
        R"(
      import QtQuick
      import QtQuick.Controls.Basic
      ApplicationWindow {
          id: window
          visible: true
          width: 380
          height: 550
          property bool running: true
          property bool connected: true
          property bool server: true
          property bool canSwitchControl: false
          property bool indicators: true
          property bool edgeGlow: true
          property string localName: "desktop"
          property string controlTarget: localName
          property string requested: ""
          property string error: ""
          property var clients: ["remote"]
          signal showIndicator(string name, int number)
          function switchControl(name) { requested = name; return true }
          function indicatorColor(name) { return 1 }
          ControlSelection {
              backend: window
              suggested: "remote"
              compact: true
              width: parent.width
          }
          ControlFeedback {
              anchors.fill: parent
              backend: window
          }
      }
    )",
        QUrl("qrc:/deskflow/qml/ControlTest.qml")
    );
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    auto *button = findItem(window->contentItem(), "switchLayoutControl");
    QVERIFY(button);
    QVERIFY(!button->isEnabled());
    QVERIFY(window->setProperty("canSwitchControl", true));
    QTRY_VERIFY(button->isEnabled());
    click(window, "switchLayoutControl");
    QTRY_COMPARE(window->property("requested").toString(), "remote");
    QCOMPARE(window->property("controlTarget").toString(), "desktop");
    QVERIFY(window->setProperty("controlTarget", "remote"));
    QTRY_VERIFY(!button->isEnabled());
    QVERIFY(window->setProperty("connected", false));
    QTRY_VERIFY(!button->isVisible());

    auto *indicator = window->findChild<QQuickWindow *>("controlIndicator");
    QVERIFY(indicator);
    QVERIFY(indicator->flags().testFlag(Qt::WindowDoesNotAcceptFocus));
    QVERIFY(indicator->flags().testFlag(Qt::WindowTransparentForInput));
    if (QGuiApplication::platformName() == "offscreen") {
      QVERIFY(QMetaObject::invokeMethod(window, "showIndicator", Q_ARG(QString, "remote"), Q_ARG(int, 0)));
      auto *glow = findItem(window->contentItem(), "inlineEdge");
      QVERIFY(glow);
      QTRY_VERIFY(glow->isVisible());
      QVERIFY(!indicator->isVisible());
      QVERIFY(window->setProperty("edgeGlow", false));
      QTRY_VERIFY(!glow->isVisible());
    }
    QCOMPARE(warnings.size(), 0);
    window->close();
  }

  void idleListener_data()
  {
    QTest::addColumn<bool>("deferred");
    QTest::newRow("immediate-stop") << false;
    QTest::newRow("deferred-stop") << true;
  }

  void idleListener()
  {
    QFETCH(bool, deferred);
    PairingProbe backend;
    backend.deferStop = deferred;
    backend.insert({{"server", true}, {"running", true}, {"connected", true}});
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}});
    engine.loadData(
        R"(
      import QtQuick
      import QtQuick.Controls.Basic
      ApplicationWindow {
          id: window
          required property var backend
          visible: true
          width: 380
          height: 550
          PairingSheet { id: sheet; backend: window.backend }
          Component.onCompleted: sheet.choose({name: "peer", host: "peer.local", paired: true})
      }
    )",
        QUrl("qrc:/deskflow/qml/ListenerTest.qml")
    );
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    auto *peer = findItem(window->contentItem(), "peerKeyboard");
    auto *confirm = findItem(window->contentItem(), "connectPeer");
    QVERIFY(peer && confirm);
    QVERIFY(!peer->isEnabled());
    backend.insert("connected", false);
    backend.insert("clients", QStringList{"client"});
    QVERIFY(!peer->isEnabled());
    backend.insert("clients", QStringList{});
    backend.insert("transfers", QVariantMap{{"active", true}});
    QVERIFY(!peer->isEnabled());
    backend.insert("transfers", QVariantMap{{"active", false}});
    QVERIFY(peer->isEnabled());
    click(window, "peerKeyboard");
    backend.insert("connected", true); // Another client arrived before confirmation.
    QVERIFY(!confirm->isEnabled());
    QCOMPARE(backend.stopRequests, 0);
    backend.insert("connected", false);
    click(window, "connectPeer");
    QCOMPARE(backend.stopRequests, 1);
    if (deferred) {
      QVERIFY(!confirm->isEnabled());
      backend.insert("running", false);
    }
    QTRY_VERIFY(confirm->isEnabled());
    QVERIFY(!backend.keyboard.has_value());
    QVERIFY(peer->property("selected").toBool());
    click(window, "connectPeer");
    QCOMPARE(backend.target, "peer.local");
    QVERIFY(backend.keyboard.has_value());
    QVERIFY(!*backend.keyboard);
    QCOMPARE(backend.stopRequests, 1);
    QVERIFY(backend.codes.isEmpty());
    QCOMPARE(warnings.size(), 0);
  }

  void pairing_data()
  {
    QTest::addColumn<bool>("known");
    QTest::addColumn<bool>("local");
    QTest::newRow("new-peer") << false << false;
    QTest::newRow("trusted-peer") << true << true;
  }

  void pairing()
  {
    QFETCH(bool, known);
    QFETCH(bool, local);
    PairingProbe backend;
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}, {"known", known}});
    engine.loadData(
        R"(
      import QtQuick
      import QtQuick.Controls.Basic
      ApplicationWindow {
          id: window
          required property var backend
          required property bool known
          visible: true
          width: 460
          height: 550
          PairingSheet {
              id: sheet
              backend: window.backend
          }
          Component.onCompleted: sheet.choose({name: "notebook", host: "notebook.local", port: 24804, paired: known})
      }
    )",
        QUrl("qrc:/deskflow/qml/PairingTest.qml")
    );
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QTRY_VERIFY(window->isExposed());
    if (!known) {
      auto *input = window->findChild<QQuickItem *>("pairingCode");
      QVERIFY(input);
      QTRY_VERIFY(input->hasActiveFocus());
      enter(window, backend.localCode);
      QVERIFY(backend.codes.isEmpty());
      enter(window, "46013");
      QVERIFY(backend.codes.isEmpty());
      enter(window, "2");
      QCOMPARE(backend.codes, QStringList{"460132"});
      QCOMPARE(backend.host, "notebook.local");
      QCOMPARE(backend.port, 24804);
      enter(window, "112233");
      QCOMPARE(backend.codes.size(), 1);
      backend.finish(false);
      QTRY_VERIFY(input->hasActiveFocus());
      enter(window, "017234");
      QCOMPARE(backend.codes, QStringList({"460132", "017234"}));
      backend.finish(true);
      QTRY_VERIFY(!input->isVisible());
    } else {
      QVERIFY(backend.codes.isEmpty());
    }
    QVERIFY(!backend.keyboard.has_value());
    click(window, local ? "localKeyboard" : "peerKeyboard");
    click(window, "connectPeer");
    QCOMPARE(backend.target, "notebook.local");
    QVERIFY(backend.keyboard.has_value());
    QCOMPARE(*backend.keyboard, local);
    QCOMPARE(warnings.size(), 0);
    window->close();
  }
};

QTEST_MAIN(QuickPairingUiTests)
#include "QuickPairingUiTests.moc"
