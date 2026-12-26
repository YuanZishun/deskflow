/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/TlsUtility.h"
#include "gui/quick/QuickController.h"
#include "gui/quick/QuickWindow.h"
#include "net/FingerprintDatabase.h"

#include <QApplication>
#include <QJSValue>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNetworkInterface>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <algorithm>

#ifndef Q_OS_WIN
#include <poll.h>
#include <unistd.h>
#endif

namespace deskflow::gui {
namespace {
constexpr auto kHost = "127.0.0.1";
constexpr auto kPayload = "Deskflow loopback test";

// Only the input-process boundary is a fixture. It validates on-disk state and
// runs the real GUI IPC handshake, without interacting with a hardware desktop.
int coreFixture(const QString &role)
{
  const auto socketName = qEnvironmentVariable("DESKFLOW_SESSION_SOCKET");
  if (!socketName.startsWith("df-session-"))
    return 11;
  QSettings settings(qEnvironmentVariable("DESKFLOW_SESSION_CONFIG"), QSettings::IniFormat);
  const bool server = role == "server";
  if (settings.value(Settings::Core::CoreMode).toInt() != (server ? Settings::Server : Settings::Client))
    return 12;
  const auto other = settings.value(Settings::Core::ComputerName) == "first" ? "second" : "first";
  if (server && settings.value(Settings::Computer::Name.arg(other)) != other)
    return 13;
  if (!server && settings.value(Settings::Client::RemoteHost) != kHost)
    return 14;
  QLocalServer listener;
  if (!listener.listen(socketName) || !listener.waitForNewConnection(8000))
    return 15;
  auto *socket = listener.nextPendingConnection();
  if (!socket || (!socket->canReadLine() && !socket->waitForReadyRead(3000)))
    return 16;
  const auto hello = socket->readLine();
  if (!hello.startsWith("hello="))
    return 17;
  socket->write(hello);
  if (server)
    socket->write(QByteArray("connectionState=Listening\nconnectedClients=") + other + "\n");
  bool trusted = true;
  if (settings.value(Settings::Core::ComputerName) == "manual") {
    const auto pin = qgetenv("DESKFLOW_SESSION_PIN");
    if (pin.size() != 32)
      return 19;
    socket->write("peerFingerprint=" + pin.toHex().toUpper() + "\n");
    FingerprintDatabase db;
    db.read(QFileInfo(settings.fileName()).absolutePath() + "/tls/trusted-servers");
    trusted = db.isTrusted({QCryptographicHash::Sha256, pin});
  }
  if (trusted)
    socket->write("connectionState=Connected\n");
  socket->flush();
  if ((!socket->canReadLine() && !socket->waitForReadyRead(20000)) || socket->readLine() != "stop\n")
    return 18;
  socket->write("bye\n");
  socket->flush();
  return 0;
}

QString isolate(const QTemporaryDir &profile, const QString &name)
{
  qputenv("XDG_CONFIG_HOME", profile.path().toUtf8());
  qputenv("XDG_STATE_HOME", profile.path().toUtf8());
  Settings::setSettingsFile(profile.filePath("session.conf"));
  Settings::setStateFile(profile.filePath("session.state"));
  Settings::setValue(Settings::Core::ComputerName, name);
  Settings::setValue(Settings::Core::ProcessMode, Settings::Desktop);
  const auto socketName = "df-session-" + QUuid::createUuid().toString(QUuid::Id128).left(14);
  qputenv("DESKFLOW_SESSION_SOCKET", socketName.toUtf8());
  qputenv("DESKFLOW_SESSION_CONFIG", Settings::settingsFile().toUtf8());
  return socketName;
}

QQuickItem *findItem(QQuickItem *item, const QString &name)
{
  if (item->objectName() == name)
    return item;
  for (auto *child : item->childItems()) {
    if (auto *found = findItem(child, name))
      return found;
  }
  return nullptr;
}

bool click(QQuickWindow *window, const QString &name)
{
  QQuickItem *button = nullptr;
  if (!QTest::qWaitFor(
          [&] {
            button = findItem(window->contentItem(), name);
            return button && button->isVisible() && button->isEnabled() && button->width() > 0;
          },
          2000
      ))
    return false;
  // The old digit row and the role buttons share a popup. Qt can mark the
  // buttons visible before their final geometry has been polished.
  QSignalSpy frames(window, &QQuickWindow::frameSwapped);
  window->update();
  if (!QTest::qWaitFor([&] { return !frames.isEmpty(); }, 2000))
    return false;
  QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene(button->boundingRect().center()).toPoint());
  return true;
}

// Use the actual manual-entry page and actual pairing state machine. The only
// override is the OS-assigned test port, after the form has resolved the host.
int pairInWindow(
    QQmlApplicationEngine &engine, QuickController &controller, const QString &host, const QByteArray &line
)
{
  const auto parts = line.trimmed().split(' ');
  if (parts.size() != 2 || !parts.first().toUShort() || parts.last().size() != 6 ||
      !std::ranges::all_of(parts.last(), [](char c) { return c >= '0' && c <= '9'; }))
    return 31;
  auto *window = qobject_cast<QQuickWindow *>(loadQuickWindow(engine, controller));
  if (!window || !QTest::qWaitFor([&] { return window->isExposed(); }) || !click(window, "manualConnect"))
    return 32;
  auto *address = window->findChild<QQuickItem *>("manualAddress");
  if (!address || !QTest::qWaitFor([&] { return address->hasActiveFocus(); }))
    return 33;
  for (const auto c : host)
    QTest::keyClick(window, static_cast<Qt::Key>(c.unicode()));
  if (address->property("text") != host || !click(window, "manualPair"))
    return 34;
  auto *digits = window->findChild<QQuickItem *>("pairingCode");
  auto *sheet = window->findChild<QObject *>("pairingSheet");
  if (!digits || !sheet || !QTest::qWaitFor([&] { return digits->hasActiveFocus(); }) ||
      sheet->property("host") != host || !sheet->setProperty("port", parts.first().toInt()))
    return 35;

  QSignalSpy paired(&controller, &QuickController::paired);
  for (const char digit : parts.last())
    QTest::keyClick(window, static_cast<Qt::Key>(digit));
  if (!QTest::qWaitFor([&] { return !paired.isEmpty() || !controller.pairingError().isEmpty(); }, 15000))
    return 36;
  if (paired.size() != 1 || paired.first().at(0) != "second" || paired.first().at(1) != host ||
      !QTest::qWaitFor([&] { return !digits->isVisible() && sheet->property("trusted").toBool(); }) ||
      controller.running() || controller.history().join(' ').contains(QString::fromLatin1(parts.last())))
    return 37;
  return 0;
}

#ifndef Q_OS_WIN
constexpr quint16 kReturnPort = 49153;
constexpr quint16 kDiscoveryPort = 49154;

QHostAddress lanAddress(const QHostAddress &target, bool receive)
{
  const auto interfaces = QNetworkInterface::allInterfaces();
  for (const auto &iface : interfaces) {
    if (!NetworkMonitor::isLanInterface(iface) || !iface.flags().testFlag(QNetworkInterface::CanMulticast))
      continue;
    const auto entries = iface.addressEntries();
    for (const auto &entry : entries) {
      const auto address = entry.ip();
      if (address.protocol() != QAbstractSocket::IPv4Protocol || entry.prefixLength() <= 0)
        continue;
      if (receive ? address == target : target != entry.broadcast() && target.isInSubnet(address, entry.prefixLength()))
        return address;
    }
  }
  return {};
}

// A discovery view can contain unrelated production devices. Activate only
// the delegate whose full endpoint and test name match the receiver.
QQuickItem *pairButton(QQuickItem *item, const QString &host)
{
  if (item->objectName() == "pairDevice" && item->isVisible() && item->isEnabled()) {
    for (auto *row = item->parentItem(); row; row = row->parentItem()) {
      auto data = row->property("modelData");
      if (!data.isValid())
        continue;
      if (data.metaType() == QMetaType::fromType<QJSValue>())
        data = data.value<QJSValue>().toVariant();
      const auto peer = data.toMap();
      return peer.value("host") == host && peer.value("port").toUInt() == kReturnPort &&
                     peer.value("name") == "second" && !peer.value("paired").toBool()
                 ? item
                 : nullptr;
    }
  }
  for (auto *child : item->childItems()) {
    if (auto *button = pairButton(child, host))
      return button;
  }
  return nullptr;
}

QByteArray readOffer()
{
  // Bound both waiting time and input size. Never put the code in argv or test output.
  QByteArray line;
  QDeadlineTimer limit(30000);
  while (!limit.hasExpired() && line.size() < 13) {
    pollfd fd{STDIN_FILENO, POLLIN, 0};
    char c;
    if (poll(&fd, 1, int(limit.remainingTime())) <= 0 || read(STDIN_FILENO, &c, 1) != 1)
      break;
    if (c == '\n')
      return line;
    line += c;
  }
  return {};
}
#endif
} // namespace

class QuickSessionTests final : public QObject
{
  Q_OBJECT

  static bool listen(QuickController &controller, const QTemporaryDir &profile)
  {
    if (QDir(Settings::settingsPath()) != QDir(profile.path()) || !TlsUtility::generateCertificate())
      return false;
    return controller.m_pairing.listen(
        controller.localName(), Settings::value(Settings::Security::Certificate).toString(), QHostAddress::LocalHost, 0
    );
  }

  static bool pinned(const QuickController &controller)
  {
    FingerprintDatabase db;
    db.read(controller.server() ? Settings::tlsTrustedClientsDb() : Settings::tlsTrustedServersDb());
    return db.fingerprints().size() == 1 &&
           db.isTrusted({QCryptographicHash::Sha256, controller.m_pairing.peer(kHost).fingerprint()});
  }

public:
#ifndef Q_OS_WIN
  static int lanReturn(bool receive, const QString &host, const QTemporaryDir &profile)
  {
    const QHostAddress target(host);
    if (QGuiApplication::platformName() != "offscreen" || !QuickController::validAddress(host) ||
        target.protocol() != QAbstractSocket::IPv4Protocol || target.isLoopback() ||
        (!receive && QNetworkInterface::allAddresses().contains(target)) ||
        isatty(receive ? STDOUT_FILENO : STDIN_FILENO))
      return 30;
    const auto local = lanAddress(target, receive);
    if (local.isNull())
      return 40;

    const auto endpoint = isolate(profile, receive ? "second" : "first");
    if (QDir(Settings::settingsPath()) != QDir(profile.path()) || !TlsUtility::generateCertificate())
      return 21;
    QuickController controller(QCoreApplication::applicationFilePath(), endpoint, [] { return false; });
    auto &pairing = controller.m_pairing;
    auto &discovery = controller.m_discovery;
    if (!pairing.listen(
            controller.localName(), Settings::value(Settings::Security::Certificate).toString(), local, kReturnPort
        ))
      return 22;
    controller.m_discoveryAvailable = discovery.startOnPort(controller.localName(), kReturnPort, kDiscoveryPort);
    if (!controller.m_discoveryAvailable)
      return 41;

    int result = 0;
    if (receive) {
      QHash<QString, int> callbacks;
      QObject scope;
      connect(&discovery, &Discovery::callbackRequested, &scope, [&](const QHostAddress &address, quint16 port) {
        if (port == kReturnPort)
          ++callbacks[address.toString()];
      });
      // There is no receiver window: identify is observed as a signal only.
      QSignalSpy identified(&controller, &QuickController::showIndicator);
      QTextStream(stdout) << kReturnPort << ' ' << pairing.code() << Qt::endl;
      if (!QTest::qWaitFor([&] { return !pairing.peers().isEmpty(); }, 120000))
        return 23;
      const auto peer = pairing.peers().first();
      if (peer.name != "first" || peer.port != kReturnPort)
        return 24;
      const int before = callbacks.value(peer.host);
      if (!QTest::qWaitFor([&] { return !identified.isEmpty(); }, 30000) || identified.first().at(0) != "second" ||
          identified.first().at(1).toInt() != 2)
        return 45;
      QTest::qWait(500);
      const int total = callbacks.value(peer.host);
      QTextStream(stderr) << "Authenticated LAN session: callbacks=" << total << " pairing=" << before
                          << " identify=" << total - before << Qt::endl;
      if (!total)
        result = 46; // Both operations succeeded directly.
      else if (!before || total <= before)
        result = 47; // Only one phase exercised the return path.
    } else {
      const auto offer = readOffer().trimmed().split(' ');
      if (offer.size() != 2 || offer.first() != QByteArray::number(kReturnPort) || offer.last().size() != 6 ||
          !std::ranges::all_of(offer.last(), [](char c) { return c >= '0' && c <= '9'; }))
        return 31;
      const auto code = QString::fromLatin1(offer.last());
      while (pairing.code() == code)
        pairing.rotate();

      QQmlApplicationEngine engine;
      auto *window = qobject_cast<QQuickWindow *>(loadQuickWindow(engine, controller));
      if (!window || !QTest::qWaitFor([&] { return window->isExposed(); }))
        return 32;
      if (!QTest::qWaitFor([&] { return pairButton(window->contentItem(), host) != nullptr; }, 24000))
        return 42;
      // DNS-SD may resolve after the first UDP announcement. Give it one
      // heartbeat to deliver an invitation, but still diagnose direct-only LANs.
      const auto hasInvitation = [&] {
        return std::ranges::any_of(discovery.m_peers, [&](const auto &peer) {
          return peer.host == target && peer.port == kReturnPort && peer.name == "second" &&
                 !peer.received.challenge.isEmpty() && !peer.received.expires.hasExpired();
        });
      };
      if (!QTest::qWaitFor(hasInvitation, 5000))
        QTextStream(stderr) << "No return invitation observed before pairing" << Qt::endl;
      auto *button = pairButton(window->contentItem(), host);
      // Dispatch the real QML button signal without clicking a stale coordinate
      // if the peer list has changed or the matching row is below the viewport.
      if (!button || !QMetaObject::invokeMethod(button, "clicked"))
        return 43;
      auto *digits = window->findChild<QQuickItem *>("pairingCode");
      auto *sheet = window->findChild<QObject *>("pairingSheet");
      if (!digits || !sheet || !QTest::qWaitFor([&] { return digits->hasActiveFocus(); }))
        return 35;
      QSignalSpy paired(&controller, &QuickController::paired);
      for (const char digit : offer.last()) {
        if (!digits->hasActiveFocus() || sheet->property("host") != host || sheet->property("name") != "second" ||
            sheet->property("port").toUInt() != kReturnPort || sheet->property("trusted").toBool())
          return 35;
        QTest::keyClick(window, static_cast<Qt::Key>(digit));
      }
      if (!QTest::qWaitFor([&] { return !paired.isEmpty() || !controller.pairingError().isEmpty(); }, 22000))
        return 36;
      if (paired.size() != 1 || paired.first().at(0) != "second" || paired.first().at(1) != host ||
          !sheet->property("trusted").toBool() || pairing.peer(host).port != kReturnPort ||
          controller.history().join(' ').contains(code))
        return 37;
      // A successful callback consumes the first invitation.
      if (!QTest::qWaitFor(hasInvitation, 5000))
        QTextStream(stderr) << "No return invitation observed before identify" << Qt::endl;
      bool acknowledged = false;
      connect(&pairing, &Pairing::response, &engine, [&](const Pairing::Peer &peer, const QJsonObject &reply) {
        acknowledged = peer.host == host && peer.name == "second" && reply.value("accepted").toBool();
      });
      if (!pairing.request(host, {{"type", "identify"}, {"number", 2}}) ||
          !QTest::qWaitFor([&] { return !pairing.busy(); }, 22000) || !acknowledged)
        return 44;
      QTextStream(stdout) << "QML discovery, pairing and authenticated identify verified" << Qt::endl;
    }

    if (controller.running() || pairing.peers().size() != 1 || !QFile::exists(Settings::tlsDir() + "/paired.json") ||
        QFile::exists(Settings::tlsTrustedClientsDb()) || QFile::exists(Settings::tlsTrustedServersDb()))
      return 38;
    return result;
  }

  static int lan(bool receive, const QString &host)
  {
    const QHostAddress address(host);
    if (!QuickController::validAddress(host) || address.protocol() != QAbstractSocket::IPv4Protocol ||
        (receive && (!QNetworkInterface::allAddresses().contains(address) || isatty(STDOUT_FILENO))))
      return 30;
    QTemporaryDir profile;
    if (!profile.isValid())
      return 20;
    const auto endpoint = isolate(profile, receive ? "second" : "first");
    if (QDir(Settings::settingsPath()) != QDir(profile.path()) || !TlsUtility::generateCertificate())
      return 21;
    const auto pem = Settings::value(Settings::Security::Certificate).toString();
    if (receive) {
      // This process has no controller, input backend or command handler.
      Pairing pairing(Settings::tlsDir());
      if (!pairing.listen("second", pem, address, 0))
        return 22;
      QTextStream(stdout) << pairing.port() << ' ' << pairing.code() << Qt::endl;
      if (!QTest::qWaitFor([&] { return !pairing.peers().isEmpty(); }, 120000))
        return 23;
      QTest::qWait(300); // Let the final authenticated acknowledgement drain.
      return pairing.peers().size() == 1 && pairing.peers().first().name == "first" ? 0 : 24;
    }

    // The original manual LAN initiator does not accept incoming connections.
    QuickController controller(QCoreApplication::applicationFilePath(), endpoint, [] { return false; });
    if (!controller.m_pairing.listen(controller.localName(), pem, QHostAddress::Null, 0))
      return 25;
    QQmlApplicationEngine engine;
    if (const auto result = pairInWindow(engine, controller, host, readOffer()))
      return result;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!click(window, "peerKeyboard") || controller.running() || controller.devices().size() != 1 ||
        controller.m_pairing.peer(host).name != "second" || QFile::exists(Settings::tlsTrustedClientsDb()) ||
        QFile::exists(Settings::tlsTrustedServersDb()))
      return 38;
    QTextStream(stdout) << "QML pairing verified" << Qt::endl;
    return 0;
  }
#endif

  static int receiver(bool server)
  {
    QTemporaryDir profile;
    if (!profile.isValid())
      return 20;
    QuickController controller(QCoreApplication::applicationFilePath(), isolate(profile, "second"), [] {
      return true;
    });
    if (!listen(controller, profile))
      return 21;
    // Only the parent process reads this private pipe. Never print the code in test diagnostics.
    QTextStream(stdout) << controller.m_pairing.port() << ' ' << controller.deviceCode() << Qt::endl;
    QEventLoop loop;
    bool received = false;
    auto &transfer = controller.m_transfers;
    connect(&transfer, &Transfers::changed, &loop, [&] {
      if (transfer.pending() && transfer.textMode())
        transfer.accept({});
      if (!received && transfer.receivedText() == kPayload) {
        received = true;
        QTimer::singleShot(200, &loop, &QEventLoop::quit);
      }
    });
    QTimer::singleShot(18000, &loop, &QEventLoop::quit);
    loop.exec();
    if (!received || !controller.connected() || controller.server() != server || !pinned(controller))
      return 22;
    controller.shutdown();
    return controller.running() ? 23 : 0;
  }

private Q_SLOTS:
  void initTestCase()
  {
#ifdef Q_OS_WIN
    QSKIP("Windows service profiles use a shared TLS directory. This test requires isolated user paths.");
#endif
  }

  void deniedInputDoesNotLaunch()
  {
    QTemporaryDir profile;
    QVERIFY(profile.isValid());
    QuickController controller(QCoreApplication::applicationFilePath(), isolate(profile, "local"), [] {
      return false;
    });
    QVERIFY(!controller.startClient(kHost));
    QVERIFY(!controller.startServer());
    QVERIFY(!controller.running());
    QVERIFY(controller.host().isEmpty());
    QVERIFY(!controller.error().isEmpty());
    QVERIFY(!controller.canSwitchControl());
    QVERIFY(!controller.switchControl("remote"));
    QVERIFY(!controller.canTryShortcut(0));
    QVERIFY(!controller.tryShortcut(-1));
  }

  void legacyTrustDecision()
  {
    QTemporaryDir profile;
    QVERIFY(profile.isValid());
    const auto endpoint = isolate(profile, "manual");
    const auto pin = QByteArray(32, 'b');
    qputenv("DESKFLOW_SESSION_PIN", pin);
    QuickController controller(QCoreApplication::applicationFilePath(), endpoint, [] { return true; });
    QVERIFY(controller.startClient(kHost));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.peerFingerprint().isEmpty(), 6000);
    QVERIFY(!controller.connected());
    controller.trustPeer(false);
    QTRY_VERIFY(!controller.running());
    QVERIFY(!QFile::exists(Settings::tlsTrustedServersDb()));

    QVERIFY(controller.startClient(kHost));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.peerFingerprint().isEmpty(), 6000);
    controller.trustPeer(true);
    QTRY_VERIFY_WITH_TIMEOUT(controller.connected(), 7000);
    QVERIFY(controller.peerFingerprint().isEmpty());
    QVERIFY(!QFile::exists(Settings::tlsTrustedClientsDb()));
    FingerprintDatabase db;
    db.read(Settings::tlsTrustedServersDb());
    QVERIFY(db.isTrusted({QCryptographicHash::Sha256, pin}));
    controller.shutdown();
    QVERIFY(!controller.running());
    qunsetenv("DESKFLOW_SESSION_PIN");
  }

  void session_data()
  {
    QTest::addColumn<bool>("localKeyboard");
    QTest::newRow("local keyboard") << true;
    QTest::newRow("remote keyboard") << false;
  }

  void session()
  {
    QFETCH(bool, localKeyboard);
    QTemporaryDir profile;
    QVERIFY(profile.isValid());
    const auto program = QCoreApplication::applicationFilePath();
    const auto endpoint = isolate(profile, "first");
    QProcess peer;
    peer.start(program, {"--receiver", localKeyboard ? "client" : "server"});
    QVERIFY(peer.waitForStarted());
    QuickController controller(program, endpoint, [] { return true; });
    QVERIFY(listen(controller, profile));
    QTRY_VERIFY_WITH_TIMEOUT(peer.canReadLine(), 8000);
    const auto hello = peer.readLine();
    const QString password = QString::fromLatin1(hello.trimmed().split(' ').last());
    while (controller.deviceCode() == password)
      controller.m_pairing.rotate();

    QQmlApplicationEngine engine;
    QCOMPARE(pairInWindow(engine, controller, kHost, hello), 0);
    QVERIFY(!pinned(controller));
    QCOMPARE(controller.devices().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(click(window, localKeyboard ? "localKeyboard" : "peerKeyboard"));
    QCOMPARE(window->findChild<QObject *>("pairingSheet")->property("localKeyboard").toBool(), localKeyboard);
    QVERIFY(click(window, "connectPeer"));
    QTRY_VERIFY_WITH_TIMEOUT(controller.connected(), 8000);
    QCOMPARE(controller.server(), localKeyboard);
    QVERIFY(pinned(controller));
    QVERIFY(controller.peerFingerprint().isEmpty());
    QVERIFY(controller.pendingClient().isEmpty());
    QVERIFY(controller.devices().first().toMap().value("online").toBool());

    controller.m_transfers.sendText(kHost, kPayload);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.m_transfers.active(), 6000);
    QVERIFY2(controller.m_transfers.error().isEmpty(), qPrintable(controller.m_transfers.error()));
    QTRY_COMPARE_WITH_TIMEOUT(peer.state(), QProcess::NotRunning, 8000);
    QCOMPARE(peer.exitStatus(), QProcess::NormalExit);
    QCOMPARE(peer.exitCode(), 0);
    controller.stop();
    QTRY_VERIFY(!controller.running());
    controller.forgetPeer(kHost);
    QVERIFY(controller.m_pairing.peers().isEmpty());
    FingerprintDatabase db;
    db.read(localKeyboard ? Settings::tlsTrustedClientsDb() : Settings::tlsTrustedServersDb());
    QVERIFY(db.fingerprints().empty());
  }
};
} // namespace deskflow::gui

int main(int argc, char **argv)
{
  using namespace deskflow::gui;
  if (argc == 2 && (qstrcmp(argv[1], "server") == 0 || qstrcmp(argv[1], "client") == 0)) {
    QCoreApplication app(argc, argv);
    return coreFixture(QString::fromLatin1(argv[1]));
  }
#ifndef Q_OS_WIN
  if (argc == 3 &&
      (qstrcmp(argv[1], "--lan-return-receiver") == 0 || qstrcmp(argv[1], "--lan-return-initiator") == 0)) {
    QTemporaryDir profile;
    if (!profile.isValid() || !qputenv("QT_QPA_PLATFORM", "offscreen") || !qputenv("QT_QUICK_BACKEND", "software") ||
        !qputenv("XDG_CONFIG_HOME", profile.path().toUtf8()) || !qputenv("XDG_STATE_HOME", profile.path().toUtf8()) ||
        !qputenv("XDG_CACHE_HOME", profile.path().toUtf8()))
      return 20;
    QApplication app(argc, argv);
    return QuickSessionTests::lanReturn(
        qstrcmp(argv[1], "--lan-return-receiver") == 0, QString::fromLatin1(argv[2]), profile
    );
  }
#endif
  QApplication app(argc, argv);
#ifndef Q_OS_WIN
  if (argc == 3 && (qstrcmp(argv[1], "--lan-receiver") == 0 || qstrcmp(argv[1], "--lan-initiator") == 0))
    return QuickSessionTests::lan(qstrcmp(argv[1], "--lan-receiver") == 0, QString::fromLatin1(argv[2]));
#endif
  if (argc == 3 && qstrcmp(argv[1], "--receiver") == 0)
    return QuickSessionTests::receiver(qstrcmp(argv[2], "server") == 0);
  QuickSessionTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "QuickSessionTests.moc"
