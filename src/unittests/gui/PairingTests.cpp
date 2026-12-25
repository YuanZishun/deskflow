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
    for (int i = 0; i < 5; ++i) {
      QCOMPARE(other.code(), correct);
      QVERIFY(local.pair(host, other.port(), wrong));
      QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
      QCOMPARE(errors.size(), i + 1);
    }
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
    QSignalSpy errors(&local, &Pairing::error);
    QVERIFY(local.pair("127.0.0.1", port, "123456"));
    QTRY_VERIFY(server.hasPendingConnections());
    server.nextPendingConnection()->abort();
    QTRY_VERIFY(!local.busy());
    QCOMPARE(errors.size(), 1);
    server.close();
    QVERIFY(local.pair("127.0.0.1", port, "123456"));
    QTRY_VERIFY(!local.busy());
    QCOMPARE(errors.size(), 2);
    local.stop();
    QVERIFY(!local.pair("127.0.0.1", port, "123456"));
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

    const auto port = other.port();
    other.stop();
    QVERIFY(other.code().isEmpty());
    deskflow::generatePemSelfSignedCert(otherKey);
    QVERIFY(other.listen("other", otherKey, QHostAddress::LocalHost, port));
    QVERIFY(local.request(host, {{"type", "connect"}}));
    QTRY_VERIFY_WITH_TIMEOUT(!local.busy(), 15000);
    QCOMPARE(requests, 1);
    QCOMPARE(replies, 1);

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
