/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <optional>

class PairingProbe : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QString localName MEMBER localName CONSTANT)
  Q_PROPERTY(QString deviceCode MEMBER localCode CONSTANT)
  Q_PROPERTY(bool pairing MEMBER busy NOTIFY changed)
  Q_PROPERTY(QString pairingError MEMBER error NOTIFY changed)

public:
  QString localName = "desktop";
  QString localCode = "763019";
  QString error;
  QString host;
  int port = 0;
  bool busy = false;
  QStringList codes;
  QString target;
  std::optional<bool> keyboard;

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
    if (accepted)
      Q_EMIT paired("notebook", host);
    else
      error = "Code expired";
    Q_EMIT changed();
  }

  Q_INVOKABLE bool connectPeer(const QString &address, bool local)
  {
    target = address;
    keyboard = local;
    return true;
  }

Q_SIGNALS:
  void changed();
  void paired(const QString &name, const QString &host);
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
    QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(item->boundingRect().center()).toPoint());
  }

private Q_SLOTS:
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
