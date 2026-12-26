/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/Settings.h"
#include "gui/quick/DebugLog.h"
#include "gui/quick/InputLink.h"
#include "gui/quick/SecureChannel.h"
#include "net/SecureUtils.h"

#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace deskflow::gui;

class InputLinkTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void localClientAndServer()
  {
    QTemporaryDir a, b;
    QVERIFY(a.isValid() && b.isValid());
    Settings::setSettingsFile(a.filePath("input.conf"));
    Settings::setStateFile(a.filePath("input.state"));
    Settings::setValue(Settings::Core::ProcessMode, Settings::Desktop);
    Settings::setValue(Settings::Security::TlsEnabled, true);
    Settings::setValue(Settings::Security::CheckPeers, true);
    const auto localKey = a.filePath("local.pem");
    const auto remoteKey = b.filePath("remote.pem");
    deskflow::generatePemSelfSignedCert(localKey);
    deskflow::generatePemSelfSignedCert(remoteKey);
    const QHostAddress loopback(QHostAddress::LocalHost);
    const auto host = loopback.toString();
    DebugLog log;
    Pairing local(a.path()), remote(b.path());
    QVERIFY(local.listen("client", localKey, loopback, 0));
    QVERIFY(remote.listen("server", remoteKey, loopback, 0));
    while (remote.code() == local.code())
      remote.rotate();
    QSignalSpy paired(&local, &Pairing::paired);
    QVERIFY(local.pair(host, remote.port(), remote.code()));
    QTRY_COMPARE(paired.size(), 1);
    InputLink client(local, log), server(remote, log);
    auto peer = local.peer(host);
    QVERIFY(peer.port);
    auto impostor = peer;
    impostor.certificate.append('x');
    QCOMPARE(client.listen(impostor), 0);
    Settings::setValue(Settings::Security::CheckPeers, false);
    QCOMPARE(client.listen(peer), 0);
    Settings::setValue(Settings::Security::CheckPeers, true);
    const auto port = client.listen(peer);
    QVERIFY(port >= 1024);
    QTcpServer fixture;
    QVERIFY(fixture.listen(loopback, 0));
    int accepted = 0;
    connect(
        &remote, &Pairing::authenticated, &server,
        [&](const Pairing::Peer &identity, SecureChannel *channel, const QJsonObject &message) {
          QCOMPARE(message, QJsonObject({{"type", "input-v1"}}));
          if (server.accept(identity, channel, fixture.serverPort())) {
            ++accepted;
            return;
          }
          QVERIFY(channel->write(R"({"accepted":false})"));
          channel->close();
        }
    );

    // Pairing alone gives no right to open a stream to the keyboard service.
    QSignalSpy rejected(&local, &Pairing::error);
    QTcpSocket input;
    input.connectToHost(loopback, port);
    QTRY_COMPARE(rejected.size(), 1);
    QTRY_COMPARE(input.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(accepted, 0);
    QVERIFY(!fixture.hasPendingConnections());

    // Simulate only the opaque local core bytes. Use the real mutually
    // authenticated protocol, including the input request and response.
    server.allowClient(remote.peer(host));
    input.connectToHost(loopback, port);
    QTRY_COMPARE(input.state(), QAbstractSocket::ConnectedState);
    const QByteArray payload("test\0data\n", 10);
    QCOMPARE(input.write(payload), payload.size());
    QTRY_VERIFY(fixture.hasPendingConnections());
    auto *output = fixture.nextPendingConnection();
    QVERIFY(output);
    QTRY_COMPARE(output->bytesAvailable(), payload.size());
    QCOMPARE(output->readAll(), payload);
    QCOMPARE(output->write("ok"), 2);
    QTRY_COMPARE(input.bytesAvailable(), 2);
    QCOMPARE(input.readAll(), "ok");
    QCOMPARE(accepted, 1);
    QVERIFY(!local.busy());
    QVERIFY(!remote.busy());
    QVERIFY(server.active());
    QVERIFY(client.active());
    server.closeStreams();
    QTRY_COMPARE(input.state(), QAbstractSocket::UnconnectedState);
    QTRY_COMPARE(output->state(), QAbstractSocket::UnconnectedState);

    QTRY_VERIFY(!client.active());
    // A layout restart may disconnect the stream but does not revoke the
    // explicitly confirmed session. A subsequent stop must revoke it.
    input.connectToHost(loopback, port);
    QTRY_VERIFY(fixture.hasPendingConnections());
    auto *second = fixture.nextPendingConnection();
    QVERIFY(second);
    QTRY_COMPARE(accepted, 2);
    QTRY_VERIFY(client.active());
    server.stop();
    QTRY_COMPARE(input.state(), QAbstractSocket::UnconnectedState);
    QTRY_VERIFY(!client.active());
    input.connectToHost(loopback, port);
    QTRY_COMPARE(rejected.size(), 2);
    QCOMPARE(accepted, 2);
    QVERIFY(!fixture.hasPendingConnections());
    client.stop();
  }
};
QTEST_GUILESS_MAIN(InputLinkTests)
#include "InputLinkTests.moc"
