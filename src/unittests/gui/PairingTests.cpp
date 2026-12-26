/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/Pairing.h"
#include "gui/quick/SecureChannel.h"
#include "net/FingerprintDatabase.h"
#include "net/SecureUtils.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <openssl/pem.h>

using namespace deskflow::gui;

class PairingTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void lanSocketsIgnoreDesktopHttpProxy()
  {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto pem = directory.filePath("local.pem");
    deskflow::generatePemSelfSignedCert(pem);
    const auto oldProxy = QNetworkProxy::applicationProxy();
    const auto restore = qScopeGuard([&] { QNetworkProxy::setApplicationProxy(oldProxy); });
    const QNetworkProxy desktop(QNetworkProxy::HttpCachingProxy, "127.0.0.1", 1);
    QNetworkProxy::setApplicationProxy(desktop);
    for (const auto &host :
         {"192.168.71.1", "10.1.2.3", "172.16.0.2", "169.254.2.3", "desk", "Mac.local", "192.0.2.7",
          "external.example"}) {
      Pairing pairing(directory.path());
      QVERIFY(pairing.listen("local", pem, QHostAddress::Null));
      bool observed = false;
      connect(&pairing, &Pairing::changed, &pairing, [&] {
        if (!pairing.busy())
          return;
        const auto *socket = pairing.findChild<QTcpSocket *>();
        pairing.stop(); // Inspect the prepared socket without contacting any host.
        QVERIFY(socket);
        const bool external = QString(host) == "192.0.2.7" || QString(host) == "external.example";
        QCOMPARE(socket->proxy().type(), external ? QNetworkProxy::DefaultProxy : QNetworkProxy::NoProxy);
        observed = true;
      });
      QVERIFY(!pairing.pair(host, 24802, "123456"));
      QVERIFY(observed);
      QCOMPARE(QNetworkProxy::applicationProxy(), desktop);
    }
  }

  void limitAttemptsAndRetry()
  {
    QTemporaryDir a, b;
    QVERIFY(a.isValid() && b.isValid());
    const auto localKey = a.filePath("local.pem");
    const auto otherKey = b.filePath("other.pem");
    deskflow::generatePemSelfSignedCert(localKey);
    deskflow::generatePemSelfSignedCert(otherKey);
    Pairing local(a.path()), other(b.path());
    QVERIFY(local.listen("local", localKey, QHostAddress::LocalHost, 0));
    QVERIFY(other.listen("other", otherKey, QHostAddress::LocalHost, 0));
    const QString host = "127.0.0.1";
    const auto correct = other.code();
    const auto wrong = QString::number((correct.toInt() + 1) % 1000000).rightJustified(6, '0');
    while (local.code() == wrong || local.code() == correct)
      local.rotate();
    QSignalSpy errors(&local, &Pairing::error);
    QSignalSpy limit(&other, &Pairing::error);
    int invitations = 0;
    local.setCallbackRequester([&](const QHostAddress &, quint16, const QByteArray &) {
      ++invitations;
      return false;
    });
    for (int i = 0; i < 5; ++i) {
      QCOMPARE(other.code(), correct);
      QVERIFY(local.pair(host, other.port(), wrong));
      QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
      QCOMPARE(errors.size(), i + 1);
    }
    QCOMPARE(invitations, 0); // A responsive peer rejected authentication. Do not try a different path.
    local.setCallbackRequester({});
    QTRY_COMPARE(limit.size(), 1);
    QVERIFY(other.code().isEmpty());
    QVERIFY(local.pair(host, other.port(), correct));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(errors.size(), 6);
    QVERIFY(local.peers().isEmpty());
    QVERIFY(other.peers().isEmpty());
    other.rotate();
    QVERIFY(!other.code().isEmpty());
    QVERIFY(other.code() != correct);
    while (local.code() == other.code())
      local.rotate();
    QVERIFY(local.pair(host, other.port(), other.code()));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(local.peers().size(), 1);
    QCOMPARE(other.peers().size(), 1);
  }

  void reverseConnection_data()
  {
    QTest::addColumn<bool>("correct");
    QTest::newRow("pair-and-authenticate") << true;
    QTest::newRow("reject-wrong-code") << false;
  }

  void reverseConnection()
  {
    QTemporaryDir a, b;
    QVERIFY(a.isValid() && b.isValid());
    const auto localKey = a.filePath("local.pem");
    const auto remoteKey = b.filePath("remote.pem");
    deskflow::generatePemSelfSignedCert(localKey);
    deskflow::generatePemSelfSignedCert(remoteKey);
    Pairing local(a.path()), remote(b.path());
    const QHostAddress loopback(QHostAddress::LocalHost);
    const auto host = loopback.toString();
    QVERIFY(local.listen("first", localKey, loopback, 0));
    QVERIFY(remote.listen("second", remoteKey, loopback, 0));
    QTcpServer unused;
    QVERIFY(unused.listen(loopback, 0));
    const auto refused = unused.serverPort();
    unused.close();

    QFETCH(bool, correct);
    const auto originalCode = remote.code();
    const auto wrong = QString::number((originalCode.toInt() + 1) % 1000000).rightJustified(6, '0');
    while (local.code() == originalCode || local.code() == wrong)
      local.rotate();
    QList<QByteArray> invitations;
    local.setCallbackRequester([&](const QHostAddress &address, quint16 port, const QByteArray &nonce) {
      if (address != loopback || port != (invitations.isEmpty() ? refused : local.peer(host).port))
        return false;
      invitations.append(nonce);
      return true;
    });
    QSignalSpy errors(&local, &Pairing::error);
    QSignalSpy paired(&local, &Pairing::paired);
    local.pair(host, refused, correct ? originalCode : wrong);
    QTRY_COMPARE(invitations.size(), 1);
    QVERIFY(local.busy());
    const auto nonce = invitations.first();
    QCOMPARE(nonce.size(), 32);
    QVERIFY(QByteArray::fromHex(nonce).toHex() == nonce);

    // An unsolicited reverse connection must neither receive a handshake
    // nor consume the invitation intended for the actual peer.
    QTcpSocket unrelated;
    unrelated.connectToHost(loopback, local.port());
    QTRY_COMPARE(unrelated.state(), QAbstractSocket::ConnectedState);
    auto mismatch = nonce;
    mismatch[0] = nonce[0] == '0' ? '1' : '0';
    QCOMPARE(unrelated.write("R" + mismatch), 33);
    QTRY_COMPARE(unrelated.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(unrelated.bytesAvailable(), 0);
    QVERIFY(local.busy());
    QVERIFY(local.peers().isEmpty());
    remote.respondToCallback(loopback, local.port(), nonce);
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(invitations.size(), 1);
    if (!correct) {
      QCOMPARE(errors.size(), 1);
      QVERIFY(paired.isEmpty());
      QVERIFY(local.peers().isEmpty());
      QVERIFY(remote.peers().isEmpty());
      QCOMPARE(remote.code(), originalCode);
      return;
    }

    QVERIFY(errors.isEmpty());
    QCOMPARE(paired.size(), 1);
    QCOMPARE(local.peer(host).name, "second");
    QCOMPARE(remote.peer(host).name, "first");
    QVERIFY(remote.code() != originalCode);

    // Reopen the receiver on another port. The original endpoint stored
    // by the requester now refuses TCP, but both certificate pins remain.
    const auto originalPort = local.peer(host).port;
    Pairing restored(b.path());
    QVERIFY(restored.listen("second", remoteKey, loopback, 0));
    QVERIFY(restored.port() != originalPort);
    remote.stop();
    int requests = 0;
    connect(
        &restored, &Pairing::authenticated, this,
        [&](const Pairing::Peer &peer, SecureChannel *channel, const QJsonObject &request) {
          QCOMPARE(peer.name, "first");
          QCOMPARE(request.value("type"), "identify");
          ++requests;
          QVERIFY(channel->write(R"({"accepted":true})"));
          channel->close();
        }
    );
    int replies = 0;
    connect(&local, &Pairing::response, this, [&](const Pairing::Peer &peer, const QJsonObject &response) {
      QCOMPARE(peer.name, "second");
      QVERIFY(response.value("accepted").toBool());
      ++replies;
    });
    local.request(host, {{"type", "identify"}});
    QTRY_COMPARE(invitations.size(), 2);
    QVERIFY(invitations.last() != nonce);
    restored.respondToCallback(loopback, local.port(), invitations.last());
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(requests, 1);
    QCOMPARE(replies, 1);
    QCOMPARE(paired.size(), 1);
    QVERIFY(errors.isEmpty());
  }

  void callbackStopAndTimeout()
  {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto pem = directory.filePath("local.pem");
    deskflow::generatePemSelfSignedCert(pem);
    Pairing local(directory.path());
    QSignalSpy errors(&local, &Pairing::error);
    QList<QByteArray> invitations;
    local.setCallbackRequester([&](const QHostAddress &, quint16, const QByteArray &nonce) {
      invitations.append(nonce);
      return true;
    });
    for (int i = 0; i < 2; ++i) {
      QVERIFY(local.listen("local", pem, QHostAddress::LocalHost, 0));
      QTcpServer unused;
      QVERIFY(unused.listen(QHostAddress::LocalHost, 0));
      const auto refused = unused.serverPort();
      unused.close();
      local.pair("127.0.0.1", refused, local.code() == "123456" ? "654321" : "123456");
      QTRY_COMPARE(invitations.size(), i + 1);
      QVERIFY(local.busy());
      if (i == 0) {
        local.stop();
        QVERIFY(!local.busy());
        QVERIFY(!local.port());
      }
    }
    QVERIFY(invitations.first() != invitations.last());
    // A callback delayed across stop/restart cannot claim the new request.
    QTcpSocket stale;
    stale.connectToHost(QHostAddress::LocalHost, local.port());
    QTRY_COMPARE(stale.state(), QAbstractSocket::ConnectedState);
    QCOMPARE(stale.write("R" + invitations.first()), 33);
    QTRY_COMPARE(stale.state(), QAbstractSocket::UnconnectedState);
    QVERIFY(local.busy());
    QVERIFY(errors.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 9000);
    QCOMPARE(errors.size(), 1);
    QVERIFY(errors.first().first().toString().contains("回连"));
    QVERIFY(local.peers().isEmpty());
  }

  void refuseOneSidedPairing_data()
  {
    QTest::addColumn<QString>("localName");
    QTest::addColumn<bool>("blocked");
    QTest::newRow("same-name") << QStringLiteral("OtHeR") << false;
    QTest::newRow("cannot-stage") << QStringLiteral("local") << true;
  }

  void interruptedRequestReleasesBusyState()
  {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto pem = directory.filePath("local.pem");
    deskflow::generatePemSelfSignedCert(pem);
    Pairing local(directory.path());
    QVERIFY(local.listen("local", pem, QHostAddress::Null));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const auto port = server.serverPort();
    // A hidden computer neither responds to discovery invitations nor
    // advertises a callback endpoint when its own direct request fails.
    local.respondToCallback(QHostAddress::LocalHost, port, QByteArray(32, 'a'));
    QTest::qWait(100);
    QVERIFY(!server.hasPendingConnections());
    int invitations = 0;
    local.setCallbackRequester([&](const QHostAddress &, quint16, const QByteArray &) {
      ++invitations;
      return false;
    });
    QSignalSpy errors(&local, &Pairing::error);
    QVERIFY(local.pair("127.0.0.1", port, "123456"));
    QTRY_VERIFY(server.hasPendingConnections());
    auto *remote = server.nextPendingConnection();
    QTRY_VERIFY(remote->bytesAvailable() > 0);
    remote->disconnectFromHost();
    QTRY_VERIFY(!local.busy());
    QCOMPARE(errors.size(), 1);
    const auto closed = errors.first().first().toString();
    QVERIFY(closed.contains("未收到对方数据"));
    QVERIFY(closed.contains(QString::number(port)));
    QVERIFY(!closed.contains("认证失败"));
    server.close();
    local.pair("127.0.0.1", port, "123456");
    QTRY_VERIFY(!local.busy());
    QCOMPARE(errors.size(), 2);
    const auto refused = errors.last().first().toString();
    QVERIFY(refused.contains("拒绝"));
    QVERIFY(refused.contains("防火墙"));
    QVERIFY(refused.contains("对方发起"));
    QCOMPARE(invitations, 0);
    local.stop();
    QVERIFY(!local.pair("127.0.0.1", port, "123456"));
  }

  void classifyInterruption_data()
  {
    QTest::addColumn<int>("socketError");
    QTest::addColumn<QString>("expected");
    QTest::newRow("network-after-connected") << int(QAbstractSocket::NetworkError) << QStringLiteral("网络拒绝或中断");
    QTest::newRow("timeout") << int(QAbstractSocket::SocketTimeoutError) << QStringLiteral("连接超时");
    QTest::newRow("other-protocol") << -1 << QStringLiteral("安全握手未完成");
  }

  void classifyInterruption()
  {
    QFETCH(int, socketError);
    QFETCH(QString, expected);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto pem = directory.filePath("local.pem");
    deskflow::generatePemSelfSignedCert(pem);
    Pairing local(directory.path());
    QVERIFY(local.listen("private-computer", pem, QHostAddress::Null));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const auto port = server.serverPort();
    QSignalSpy errors(&local, &Pairing::error);
    QSignalSpy diagnostics(&local, &Pairing::diagnostic);
    QVERIFY(local.pair("127.0.0.1", port, "123456"));
    QTRY_VERIFY(server.hasPendingConnections());
    auto *remote = server.nextPendingConnection();
    QTRY_VERIFY(remote->bytesAvailable() > 0);
    if (socketError >= 0) {
      // Some Qt platforms report a refused connection as NetworkError just
      // after connected(). Reproduce that ordering without a real firewall.
      auto *socket = local.findChild<QTcpSocket *>();
      QVERIFY(socket);
      QCOMPARE(socket->state(), QAbstractSocket::ConnectedState);
      Q_EMIT socket->errorOccurred(static_cast<QAbstractSocket::SocketError>(socketError));
    } else {
      remote->write("HTTP/1.1 400 private-reply\r\n\r\n");
    }
    QTRY_VERIFY(!local.busy());
    QTRY_COMPARE(remote->state(), QAbstractSocket::UnconnectedState);
    QCoreApplication::processEvents();
    QCOMPARE(errors.size(), 1);
    const auto userError = errors.first().first().toString();
    QVERIFY(userError.contains(expected));
    QVERIFY(userError.contains(QString::number(port)));
    QCOMPARE(userError.contains("未收到对方数据"), socketError >= 0);
    QVERIFY(!userError.contains("认证失败"));
    int terminal = 0;
    for (const auto &event : diagnostics) {
      const auto message = event[1].toString();
      for (const auto *secret : {"private-computer", "private-reply", "127.0.0.1", "123456", ".pem"})
        QVERIFY(!message.contains(secret) && !userError.contains(secret));
      if (event[0].toString() == "error") {
        ++terminal;
        QVERIFY(message.contains(socketError >= 0 ? "Qt 错误" : "Mbed TLS 错误"));
      }
    }
    QCOMPARE(terminal, 1);
    QVERIFY(local.peers().isEmpty());
  }

  void refuseOneSidedPairing()
  {
    QFETCH(QString, localName);
    QFETCH(bool, blocked);
    QTemporaryDir a, b;
    QVERIFY(a.isValid() && b.isValid());
    const auto localKey = a.filePath("local.pem");
    const auto otherKey = b.filePath("other.pem");
    deskflow::generatePemSelfSignedCert(localKey);
    deskflow::generatePemSelfSignedCert(otherKey);
    Pairing local(a.path()), other(b.path());
    QVERIFY(local.listen(localName, localKey, QHostAddress::LocalHost, 0));
    QVERIFY(other.listen("other", otherKey, QHostAddress::LocalHost, 0));
    if (blocked)
      QVERIFY(QDir(a.path()).mkdir("paired.json"));
    while (local.code() == other.code())
      local.rotate();
    QSignalSpy errors(&local, &Pairing::error);
    QVERIFY(local.pair("127.0.0.1", other.port(), other.code()));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(errors.size(), 1);
    QVERIFY(local.peers().isEmpty());
    QVERIFY(other.peers().isEmpty());
    QVERIFY(!QFile::exists(b.filePath("paired.json")));
  }

  void expiredRecordCanBeRevoked()
  {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto pem = directory.filePath("peer.pem");
    deskflow::generatePemSelfSignedCert(pem);
    QFile input(pem);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto bytes = input.readAll();
    std::unique_ptr<BIO, decltype(&BIO_free)> buffer(BIO_new_mem_buf(bytes.data(), int(bytes.size())), BIO_free);
    QVERIFY(buffer);
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
        PEM_read_bio_PrivateKey(buffer.get(), nullptr, nullptr, nullptr), EVP_PKEY_free
    );
    std::unique_ptr<X509, decltype(&X509_free)> cert(
        PEM_read_bio_X509(buffer.get(), nullptr, nullptr, nullptr), X509_free
    );
    QVERIFY(key && cert);
    QVERIFY(X509_gmtime_adj(X509_getm_notBefore(cert.get()), -172800));
    QVERIFY(X509_gmtime_adj(X509_getm_notAfter(cert.get()), -86400));
    QVERIFY(X509_sign(cert.get(), key.get(), EVP_sha256()) > 0);
    QByteArray der(i2d_X509(cert.get(), nullptr), Qt::Uninitialized);
    auto *out = reinterpret_cast<unsigned char *>(der.data());
    QCOMPARE(i2d_X509(cert.get(), &out), der.size());
    const QString host = "127.0.0.1";
    QJsonObject stored{
        {"host", host}, {"name", "peer"}, {"port", 24802}, {"cert", QString::fromLatin1(der.toBase64())}
    };
    QFile file(directory.filePath("paired.json"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QJsonDocument(QJsonArray{stored}).toJson()) > 0);
    file.close();
    Pairing local(directory.path());
    QCOMPARE(local.peer(host).certificate, der);
    const auto localPem = directory.filePath("local.pem");
    deskflow::generatePemSelfSignedCert(localPem);
    QVERIFY(local.listen("local", localPem, QHostAddress::LocalHost, 0));
    QVERIFY(!local.request(host, {{"type", "connect"}}));
    QVERIFY(local.forget(host));
    QVERIFY(Pairing(directory.path()).peers().isEmpty());
  }

  void authenticateAndReconnect()
  {
    QTemporaryDir a;
    QTemporaryDir b;
    QVERIFY(a.isValid() && b.isValid());
    const auto localKey = a.filePath("local.pem");
    const auto otherKey = b.filePath("other.pem");
    deskflow::generatePemSelfSignedCert(localKey);
    deskflow::generatePemSelfSignedCert(otherKey);
    Pairing local(a.path());
    Pairing other(b.path());
    const QString host = "127.0.0.1";
    QVERIFY(local.listen("local", localKey, QHostAddress::LocalHost, 0));
    QVERIFY(other.listen("other", otherKey, QHostAddress::LocalHost, 0));
    QSignalSpy paired(&local, &Pairing::paired);
    QSignalSpy errors(&local, &Pairing::error);
    const auto expired = other.code();
    QCOMPARE(expired.size(), 6);
    other.rotate();
    QVERIFY(expired != other.code());
    QVERIFY(!local.pair(host, other.port(), local.code()));
    QVERIFY(!local.pair(host, other.port(), "12345"));
    QVERIFY(!local.pair(host, other.port(), "aa0001"));
    while (local.code() == expired || local.code() == other.code())
      local.rotate();
    errors.clear();
    QVERIFY(local.pair(host, other.port(), expired));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(errors.count(), 1);
    QVERIFY(local.peers().isEmpty());
    QVERIFY(other.peers().isEmpty());
    const auto password = other.code();
    QVERIFY(local.pair(host, other.port(), password));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(other.peers().size(), 1);
    QVERIFY2(errors.size() == 1, qPrintable(errors.last().first().toString()));
    QCOMPARE(paired.size(), 1);
    QCOMPARE(other.peer(host).name, "local");
    QVERIFY(password != other.code());
    QCOMPARE(local.peer(host).name, "other");
    Pairing restored(a.path());
    QCOMPARE(restored.peer(host), local.peer(host));
    errors.clear();

    int requests = 0;
    connect(
        &other, &Pairing::authenticated, this,
        [&](const Pairing::Peer &peer, SecureChannel *channel, const QJsonObject &message) {
          QCOMPARE(peer.name, "local");
          QCOMPARE(message["type"], "connect");
          QVERIFY(channel->write(R"({"accepted":true})"));
          channel->close();
          ++requests;
        }
    );
    int replies = 0;
    connect(&local, &Pairing::response, this, [&](const Pairing::Peer &, const QJsonObject &response) {
      QVERIFY(response.value("accepted").toBool());
      ++replies;
    });
    QVERIFY(local.request(host, {{"type", "connect"}}));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(requests, 1);
    QCOMPARE(replies, 1);
    QCoreApplication::processEvents();
    QVERIFY(errors.isEmpty());

    const auto port = other.port();
    other.stop();
    QVERIFY(other.code().isEmpty());
    deskflow::generatePemSelfSignedCert(otherKey);
    QVERIFY(other.listen("other", otherKey, QHostAddress::LocalHost, port));
    QVERIFY(local.request(host, {{"type", "connect"}}));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(requests, 1);
    QCOMPARE(replies, 1);
    QCOMPARE(errors.size(), 1);
    QVERIFY(errors.first().first().toString().contains("证书"));
    QVERIFY(!errors.first().first().toString().contains("设备码"));

    FingerprintDatabase db;
    db.addTrusted({QCryptographicHash::Sha256, local.peer(host).fingerprint()});
    db.addTrusted({QCryptographicHash::Sha256, QByteArray(32, 'a')});
    QVERIFY(db.write(a.filePath("trusted-clients")));
    QVERIFY(local.forget(host));
    QVERIFY(local.peers().isEmpty());
    QVERIFY(!local.request(host, {{"type", "connect"}}));
    FingerprintDatabase after;
    after.read(a.filePath("trusted-clients"));
    QCOMPARE(after.fingerprints().size(), 1);
    QCOMPARE(after.fingerprints().first().data, QByteArray(32, 'a'));
    QVERIFY(Pairing(a.path()).peers().isEmpty());
  }
};

QTEST_GUILESS_MAIN(PairingTests)
#include "PairingTests.moc"
