/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/TlsUtility.h"
#include "gui/quick/QuickController.h"
#include "net/FingerprintDatabase.h"

#include <QApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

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
    const auto hello = peer.readLine().trimmed().split(' ');
    QCOMPARE(hello.size(), 2);
    const QString password = QString::fromLatin1(hello.last());
    while (controller.deviceCode() == password)
      controller.m_pairing.rotate();

    QSignalSpy paired(&controller, &QuickController::paired);
    QVERIFY(controller.pair(kHost, hello.first().toInt(), password));
    QTRY_COMPARE_WITH_TIMEOUT(paired.size(), 1, 8000);
    QVERIFY(!controller.running());
    QVERIFY(!pinned(controller));
    QCOMPARE(controller.devices().size(), 1);
    QVERIFY(!controller.history().join(' ').contains(password));
    QVERIFY(controller.connectPeer(kHost, localKeyboard));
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
  QApplication app(argc, argv);
  if (argc == 3 && qstrcmp(argv[1], "--receiver") == 0)
    return QuickSessionTests::receiver(qstrcmp(argv[2], "server") == 0);
  QuickSessionTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "QuickSessionTests.moc"
