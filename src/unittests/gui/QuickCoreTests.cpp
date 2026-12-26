/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/ipc/InputFallback.h"
#include "deskflow/ipc/ParentControl.h"
#include "gui/core/CoreProcess.h"

#include <QApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QUuid>

using deskflow::core::ConnectionRefusal;
using deskflow::core::ConnectionState;
using deskflow::core::ProcessState;
using deskflow::core::ipc::InputFallback;
using deskflow::gui::CoreProcess;

namespace {

// The child speaks just the local GUI protocol. It never instantiates an input
// backend or opens the production IPC socket, and exits on a bounded timeout.
int fixture(const QString &role)
{
  if (qEnvironmentVariableIsSet("DESKFLOW_TEST_FALLBACK")) {
    const auto hint = qgetenv(InputFallback::environment);
    const bool correct = qgetenv("DESKFLOW_TEST_FALLBACK") == "on"
                             ? role == "client" && InputFallback::decode(hint) == 49153
                             : hint.isNull();
    QTextStream(stdout) << (correct ? "fallback scope OK" : "fallback scope mismatch") << Qt::endl;
    return correct ? 0 : 25;
  }
  if (qEnvironmentVariableIsSet("DESKFLOW_TEST_IDLE")) {
    QTimer::singleShot(10000, QCoreApplication::instance(), &QCoreApplication::quit);
    return QCoreApplication::exec();
  }
  const auto endpoint = qEnvironmentVariable("DESKFLOW_TEST_ENDPOINT");
  QLocalServer listener;
  if (!endpoint.startsWith("df-test-") || !listener.listen(endpoint) || !listener.waitForNewConnection(10000))
    return 10;
  auto *socket = listener.nextPendingConnection();
  if (!socket || (!socket->canReadLine() && !socket->waitForReadyRead(5000)))
    return 11;
  const auto hello = socket->readLine();
  if (!hello.startsWith("hello="))
    return 12;
  socket->write(hello);
  if (role == "server" && qEnvironmentVariableIsSet("DESKFLOW_TEST_CONTROL")) {
    deskflow::core::ipc::ParentControl pipe;
    QEventLoop loop;
    int received = 0;
    if (!pipe.listen([&](const auto &message) {
          ++received;
          if (received == 1 && message.line() == "focus:first\n")
            socket->write("controlTarget=first\n");
          else if (received == 2 && message.line() == "next:first\n")
            socket->write("controlFailed\n");
          else
            loop.exit(15);
        }))
      return 16;
    QObject::connect(socket, &QLocalSocket::readyRead, &loop, [&] {
      if (socket->canReadLine())
        loop.exit(socket->readLine() == "stop\n" && received == 2 ? 0 : 17);
    });
    QTimer::singleShot(10000, &loop, [&] { loop.exit(18); });
    socket->write("controlPipe=stdin-v1\nconnectionState=Connected\nconnectedClients=first\n");
    const int result = loop.exec();
    socket->write("bye\n");
    socket->waitForBytesWritten(1000);
    return result;
  }
  if (role == "server") {
    socket->write("connectionState=Listening\ncontrolTarget=local\n");
    socket->write("connectedClients=first,second\nconnectionState=Connected\ncontrolTarget=second\n");
    socket->write("connectedClients=first\ncontrolTarget=local\n");
  } else {
    socket->write("connectionRefused=UnknownClient\nretryIn=2\n");
    socket->write("secureSocket=TLSv1.3\nconnectionState=Connected\ncontrolTarget=ignored\n");
  }
  if (!socket->waitForBytesWritten(3000))
    return 13;
  if ((!socket->canReadLine() && !socket->waitForReadyRead(10000)) || socket->readLine() != "stop\n")
    return 14;
  socket->write("bye\n");
  socket->waitForBytesWritten(1000);
  return 0;
}

} // namespace

class QuickCoreTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase()
  {
    QVERIFY(m_dir.isValid());
    qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    qputenv("XDG_STATE_HOME", m_dir.path().toUtf8());
    Settings::setSettingsFile(m_dir.filePath("test.conf"));
    Settings::setStateFile(m_dir.filePath("test.state"));
    Settings::setValue(Settings::Core::ProcessMode, Settings::Desktop);
    Settings::setValue(Settings::Core::ComputerName, "local");
    Settings::setValue(Settings::Server::ExternalConfig, true);
    Settings::setValue(Settings::Server::ExternalConfigFile, m_dir.filePath("server.conf"));
    QFile file(m_dir.filePath("server.conf"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("section: links\nend\n");
  }

  void init()
  {
    qunsetenv("DESKFLOW_TEST_IDLE");
    qunsetenv("DESKFLOW_TEST_CONTROL");
    Settings::setValue(Settings::Server::ExternalConfig, true);
    m_endpoint = "df-test-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
    qputenv("DESKFLOW_TEST_ENDPOINT", m_endpoint.toUtf8());
  }

  void serverTransitions()
  {
    ServerConfig config;
    CoreProcess core(config, QCoreApplication::applicationFilePath(), m_endpoint);
    core.enableDesktopControl();
    core.setMode(Settings::Server);
    QSignalSpy states(&core, &CoreProcess::connectionStateChanged);
    QSignalSpy targets(&core, &CoreProcess::controlTargetChanged);
    QSignalSpy clients(&core, &CoreProcess::connectedClientsChanged);
    core.start();
    QCOMPARE(core.processState(), ProcessState::Started);
    QCOMPARE(core.connectionState(), ConnectionState::Connecting);
    auto *child = core.findChild<QProcess *>();
    QVERIFY(child);
    QSignalSpy finished(child, &QProcess::finished);
    QTRY_COMPARE_WITH_TIMEOUT(targets.count(), 3, 7000);
    QCOMPARE(states.count(), 3);
    QCOMPARE(states.at(1).first().value<ConnectionState>(), ConnectionState::Listening);
    QCOMPARE(states.at(2).first().value<ConnectionState>(), ConnectionState::Connected);
    QCOMPARE(targets.at(0).first().toString(), "local");
    QCOMPARE(targets.at(1).first().toString(), "second");
    QCOMPARE(targets.at(2).first().toString(), "local");
    QCOMPARE(clients.count(), 2);
    QCOMPARE(clients.first().first().toStringList(), QStringList({"first", "second"}));
    QVERIFY(!core.canControl());
    QVERIFY(!core.switchControl("first"));
    core.stop();
    QTRY_COMPARE(core.processState(), ProcessState::Stopped);
    QCOMPARE(core.connectionState(), ConnectionState::Disconnected);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().first().toInt(), 0);
  }

  void fallbackValidation()
  {
    const auto valid = InputFallback::encode(49153);
    const auto prefix = valid.left(valid.lastIndexOf(':') + 1);
    QCOMPARE(InputFallback::decode(valid), 49153);
    QCOMPARE(InputFallback::decode(InputFallback::encode(65535)), 65535);
    QVERIFY(!InputFallback::decode(QByteArray()));
    QVERIFY(!InputFallback::decode("v1:other-build:49153"));
    for (const auto *invalid :
         {"0", "1023", "65536", " +12345", "49153 ", "049153", "-1", "49153\n", "49153,49154", "127.0.0.1:49153"})
      QVERIFY(!InputFallback::decode(prefix + invalid));
  }

  void fallbackEnvironment_data()
  {
    QTest::addColumn<QString>("scenario");
    for (auto name : {"paired", "manual", "classic", "server", "reselected", "differentHost", "noTls", "noChecks"})
      QTest::newRow(name) << QString::fromLatin1(name);
  }

  void fallbackEnvironment()
  {
#if !defined(Q_OS_MACOS) && !defined(Q_OS_LINUX) && !defined(Q_OS_WIN)
    QSKIP("This platform does not support desktop control");
#endif
    QFETCH(QString, scenario);
    const bool paired = scenario == "paired";
    const QString remote = "paired.local";
    Settings::setValue(Settings::Client::RemoteHost, remote);
    Settings::setValue(Settings::Security::TlsEnabled, scenario != "noTls");
    Settings::setValue(Settings::Security::CheckPeers, scenario != "noChecks");
    const auto cleanup = qScopeGuard([] {
      qunsetenv("DESKFLOW_TEST_FALLBACK");
      qunsetenv(InputFallback::environment);
      Settings::setValue(Settings::Security::TlsEnabled, true);
      Settings::setValue(Settings::Security::CheckPeers, true);
      Settings::setValue(Settings::Client::RemoteHost);
    });
    // A valid-looking inherited value must never be forwarded.
    qputenv(InputFallback::environment, InputFallback::encode(49154));
    qputenv("DESKFLOW_TEST_FALLBACK", paired ? "on" : "off");
    ServerConfig config;
    CoreProcess core(config, QCoreApplication::applicationFilePath(), m_endpoint);
    if (scenario != "classic")
      core.enableDesktopControl();
    core.setMode(scenario == "server" ? Settings::Server : Settings::Client);
    core.setAddress(scenario == "differentHost" ? QStringLiteral("other.local") : remote);
    if (scenario != "manual")
      core.setInputFallbackPort(49153);
    if (scenario == "reselected")
      core.setAddress(remote);
    QSignalSpy log(&core, &CoreProcess::logLine);
    core.start();
    QTRY_VERIFY(!log.isEmpty());
    QCOMPARE(log.first().first().toString(), "fallback scope OK");
    core.cleanup();
    QCOMPARE(Settings::value(Settings::Client::RemoteHost).toString(), remote);
    QCOMPARE(qgetenv(InputFallback::environment), InputFallback::encode(49154));
  }

  void parentControl()
  {
#if !defined(Q_OS_MACOS) && !defined(Q_OS_LINUX) && !defined(Q_OS_WIN)
    QSKIP("This platform does not support verifying the parent IPC endpoint");
#endif
    qputenv("DESKFLOW_TEST_CONTROL", "1");
    ServerConfig config;
    CoreProcess core(config, QCoreApplication::applicationFilePath(), m_endpoint);
    core.enableDesktopControl();
    QSignalSpy targets(&core, &CoreProcess::controlTargetChanged);
    QSignalSpy failures(&core, &CoreProcess::controlFailed);
    core.setMode(Settings::Server);
    QVERIFY(!core.switchControl("first"));
    core.start();
    QTRY_VERIFY_WITH_TIMEOUT(core.canControl(), 7000);
    QVERIFY(!core.switchControl("offline"));
    QVERIFY(!core.switchControl("first\nfocus:local"));
    QVERIFY(!core.tryShortcut("first", "next")); // External configuration
    Settings::setValue(Settings::Server::ExternalConfig, false);
    QVERIFY(!core.tryShortcut("first", "focus"));
    QVERIFY(!core.tryShortcut("first", "keystroke"));
    QVERIFY(!core.tryShortcut("local", "play"));
    QVERIFY(core.switchControl("first"));
    QVERIFY(targets.isEmpty());
    QTRY_COMPARE(targets.size(), 1);
    QCOMPARE(targets.first().first().toString(), "first");
    QVERIFY(core.tryShortcut("first", "next"));
    QTRY_COMPARE(failures.size(), 1);
    QCOMPARE(targets.size(), 1);
    core.stop();
    QTRY_COMPARE(core.processState(), ProcessState::Stopped);
    QVERIFY(!core.canControl());
  }

  void rejectUnrelatedServer()
  {
#if !defined(Q_OS_MACOS) && !defined(Q_OS_LINUX) && !defined(Q_OS_WIN)
    QSKIP("This platform does not support verifying the parent IPC endpoint");
#endif
    QLocalServer unrelated;
    QVERIFY(unrelated.listen(m_endpoint));
    connect(&unrelated, &QLocalServer::newConnection, &unrelated, [&] {
      if (auto *peer = unrelated.nextPendingConnection())
        peer->write("hello=fake\ncontrolPipe=stdin-v1\nconnectionState=Connected\ncontrolTarget=other\n");
    });
    qputenv("DESKFLOW_TEST_IDLE", "1");
    ServerConfig config;
    CoreProcess core(config, QCoreApplication::applicationFilePath(), m_endpoint);
    core.enableDesktopControl();
    core.setMode(Settings::Server);
    QSignalSpy rejected(&core, &CoreProcess::controlChannelRejected);
    QSignalSpy targets(&core, &CoreProcess::controlTargetChanged);
    core.start();
    QTRY_COMPARE_WITH_TIMEOUT(rejected.count(), 1, 7000);
    QVERIFY(!core.canControl());
    QVERIFY(targets.isEmpty());
    QCOMPARE(core.connectionState(), ConnectionState::Connecting);
    core.cleanup();
    QTRY_COMPARE(core.processState(), ProcessState::Stopped);
  }

  void restartBeforeHandshake()
  {
    qputenv("DESKFLOW_TEST_IDLE", "1");
    ServerConfig config;
    CoreProcess core(config, QCoreApplication::applicationFilePath(), m_endpoint);
    core.enableDesktopControl();
    core.setMode(Settings::Server);
    QSignalSpy targets(&core, &CoreProcess::controlTargetChanged);
    QSignalSpy rejected(&core, &CoreProcess::controlChannelRejected);
    core.start();
    QTest::qWait(100);
    qunsetenv("DESKFLOW_TEST_IDLE");
    core.restart();
    QTRY_COMPARE_WITH_TIMEOUT(targets.count(), 3, 7000);
    QCOMPARE(core.findChildren<QProcess *>().size(), 1);
    auto *child = core.findChild<QProcess *>();
    QSignalSpy finished(child, &QProcess::finished);
    // Both the cancelled and the current handshake timer would have fired by now.
    QTest::qWait(300);
    QCOMPARE(targets.count(), 3);
    QVERIFY(rejected.isEmpty());
    QCOMPARE(core.connectionState(), ConnectionState::Connected);
    core.stop();
    QTRY_COMPARE(core.processState(), ProcessState::Stopped);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().first().toInt(), 0);
  }

  void clientFeedbackAndCleanup()
  {
    ServerConfig config;
    CoreProcess core(config, QCoreApplication::applicationFilePath(), m_endpoint);
    core.enableDesktopControl();
    core.setMode(Settings::Client);
    core.setAddress("host.local");
    QSignalSpy refused(&core, &CoreProcess::connectionRefused);
    QSignalSpy retry(&core, &CoreProcess::retryIn);
    QSignalSpy targets(&core, &CoreProcess::controlTargetChanged);
    core.start();
    QCOMPARE(core.connectionState(), ConnectionState::Connecting);
    QTRY_COMPARE_WITH_TIMEOUT(core.connectionState(), ConnectionState::Connected, 7000);
    QCOMPARE(refused.count(), 1);
    QCOMPARE(refused.first().first().value<ConnectionRefusal>(), ConnectionRefusal::UnknownClient);
    QCOMPARE(retry.count(), 1);
    QCOMPARE(retry.first().first().toInt(), 2);
    QCOMPARE(core.secureSocketVersion(), "TLSv1.3");
    QVERIFY(!core.canControl());
    QVERIFY(!core.switchControl("local"));
    core.cleanup();
    QTRY_COMPARE(core.processState(), ProcessState::Stopped);
    QCOMPARE(core.connectionState(), ConnectionState::Disconnected);
    QVERIFY(targets.isEmpty());
  }

private:
  QTemporaryDir m_dir;
  QString m_endpoint;
};

int main(int argc, char **argv)
{
  if (argc == 2 && (qstrcmp(argv[1], "server") == 0 || qstrcmp(argv[1], "client") == 0)) {
    QCoreApplication app(argc, argv);
    return fixture(QString::fromLatin1(argv[1]));
  }
  QApplication app(argc, argv);
  QuickCoreTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "QuickCoreTests.moc"
