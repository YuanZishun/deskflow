/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/SecureChannel.h"
#include "net/SecureUtils.h"

#include <QNetworkProxy>
#include <QSignalSpy>
#include <QSslCertificate>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using deskflow::gui::SecureChannel;

namespace {
struct Loopback
{
  QTcpServer listener;
  QTcpSocket client;
  QPointer<QTcpSocket> accepted;

  bool open()
  {
    listener.setProxy(QNetworkProxy::NoProxy);
    if (!listener.listen(QHostAddress::LocalHost, 0))
      return false;
    client.setProxy(QNetworkProxy::NoProxy);
    client.connectToHost(QHostAddress::LocalHost, listener.serverPort());
    if (!client.waitForConnected(3000) || (!listener.hasPendingConnections() && !listener.waitForNewConnection(3000)))
      return false;
    accepted = listener.nextPendingConnection();
    return accepted;
  }
};

QByteArray binary(int size)
{
  QByteArray data(size, Qt::Uninitialized);
  for (int i = 0; i < size; ++i)
    data[i] = static_cast<char>(i % 251); // Includes null bytes and embedded newlines.
  return data;
}
} // namespace

class SecureStreamTests : public QObject
{
  Q_OBJECT
  QTemporaryDir m_dir;
  const QString m_a = m_dir.filePath("a.pem");
  const QString m_b = m_dir.filePath("b.pem");
  QByteArray m_pinA, m_pinB;

private Q_SLOTS:
  void initTestCase()
  {
    QVERIFY(m_dir.isValid());
    deskflow::generatePemSelfSignedCert(m_a);
    deskflow::generatePemSelfSignedCert(m_b);
    m_pinA = QSslCertificate::fromPath(m_a).value(0).toDer();
    m_pinB = QSslCertificate::fromPath(m_b).value(0).toDer();
    QVERIFY(!m_pinA.isEmpty() && !m_pinB.isEmpty() && m_pinA != m_pinB);
  }

  void pairingCannotForward()
  {
    Loopback wire, local;
    QVERIFY(wire.open() && local.open());
    SecureChannel a(&wire.client, true), b(wire.accepted, false);
    QSignalSpy ready(&a, &SecureChannel::ready);
    QSignalSpy messages(&b, &SecureChannel::message);
    QVERIFY(!a.forwardLoopback(local.accepted));
    QVERIFY(b.startPairing("123456"));
    QVERIFY(a.startPairing("123456"));
    QTRY_COMPARE(ready.size(), 1);
    QVERIFY(!a.startTrusted(m_a, {m_pinB}));
    QVERIFY(!a.forwardLoopback(local.accepted));
    QCOMPARE(local.accepted->parent(), &local.listener);
    QVERIFY(!a.write("invalid\nframe"));
    QVERIFY(!a.write(QByteArray(12288, 'x')));
    QVERIFY(a.write("ordinary"));
    QTRY_COMPARE(messages.size(), 1);
    QCOMPARE(messages.first().first().toByteArray(), "ordinary");
  }

  void wrongPinCannotForward()
  {
    Loopback wire, local;
    QVERIFY(wire.open() && local.open());
    SecureChannel a(&wire.client, true), b(wire.accepted, false);
    QSignalSpy ready(&a, &SecureChannel::ready);
    QSignalSpy failed(&a, &SecureChannel::failed);
    QVERIFY(b.startTrusted(m_b, {m_pinA}));
    QVERIFY(a.startTrusted(m_a, {m_pinA}));
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY(ready.isEmpty());
    QVERIFY(!a.forwardLoopback(local.accepted));
    QCOMPARE(local.accepted->parent(), &local.listener);
  }

  void streamHandoffAndBackpressure()
  {
    Loopback wire, left, right;
    QVERIFY(wire.open() && left.open() && right.open());
    SecureChannel a(&wire.client, true), b(wire.accepted, false);
    QSignalSpy ready(&a, &SecureChannel::ready);
    QSignalSpy failedA(&a, &SecureChannel::failed), failedB(&b, &SecureChannel::failed);
    QSignalSpy messagesA(&a, &SecureChannel::message), messagesB(&b, &SecureChannel::message);
    QVERIFY(b.startTrusted(m_b, {m_pinA}));
    QVERIFY(a.startTrusted(m_a, {m_pinB}));
    QVERIFY(!a.forwardLoopback(left.accepted));
    QTRY_COMPARE(ready.size(), 1);
    QTcpSocket idle;
    QVERIFY(!a.forwardLoopback(nullptr));
    QVERIFY(!a.forwardLoopback(&idle));
    QVERIFY(!a.forwardLoopback(&wire.client));
    // Exercise an in-progress non-loopback endpoint without opening a socket.
    struct Pending : QTcpSocket
    {
      Pending()
      {
        setProxy(QNetworkProxy::NoProxy);
        setPeerName("192.0.2.1");
        setSocketState(ConnectingState);
      }
      ~Pending() override
      {
        setSocketState(UnconnectedState);
      }
    } nonLocal;
    QVERIFY(!a.forwardLoopback(&nonLocal));

    // Both core sockets have buffered bytes before the control exchange.
    const auto greeting = binary(20003);
    QCOMPARE(left.client.write(greeting), greeting.size());
    QCOMPARE(right.client.write(greeting), greeting.size());
    QTRY_COMPARE(left.accepted->bytesAvailable(), greeting.size());
    QTRY_COMPARE(right.accepted->bytesAvailable(), greeting.size());
    const auto request = QByteArray(R"({"type":"input"})") + QByteArray(9057, ' ');
    const auto reply = QByteArray(R"({"accepted":true})");
    connect(&b, &SecureChannel::message, &b, [&](const QByteArray &message) {
      QCOMPARE(message, request);
      QVERIFY(b.write(reply));
      QVERIFY(b.forwardLoopback(right.accepted));
    });
    connect(&a, &SecureChannel::message, &a, [&](const QByteArray &message) {
      QCOMPARE(message, reply);
      QVERIFY(a.forwardLoopback(left.accepted));
    });
    QVERIFY(a.write(request));
    QTRY_COMPARE(left.client.bytesAvailable(), greeting.size());
    QTRY_COMPARE(right.client.bytesAvailable(), greeting.size());
    QCOMPARE(left.client.readAll(), greeting);
    QCOMPARE(right.client.readAll(), greeting);
    QCOMPARE(left.accepted->parent(), &a);
    QCOMPARE(right.accepted->parent(), &b);
    QVERIFY(!a.forwardLoopback(left.accepted));
    QVERIFY(!a.write("must-not-enter-stream"));
    QVERIFY(wire.client.property("transferring").toBool());

    // Stall one sink while the reverse direction continues to flow.
    right.client.setReadBufferSize(1);
    right.accepted->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, 16384);
    const auto forward = binary(4 * 1024 * 1024 + 37);
    const auto reverse = binary(2 * 1024 * 1024 + 17);
    QCOMPARE(left.client.write(forward), forward.size());
    QTRY_COMPARE(right.client.bytesAvailable(), 1);
    QCOMPARE(right.client.write(reverse), reverse.size());
    QTRY_COMPARE_WITH_TIMEOUT(left.client.bytesAvailable(), reverse.size(), 15000);
    QCOMPARE(left.client.readAll(), reverse);
    for (auto *socket : {&wire.client, wire.accepted.data(), left.accepted.data(), right.accepted.data()}) {
      QVERIFY(socket);
      QVERIFY(socket->readBufferSize() > 0 && socket->readBufferSize() <= 65536);
      QVERIFY(socket->bytesToWrite() <= 49152);
    }
    auto firstByte = right.client.readAll();
    right.client.setReadBufferSize(0);
    QTRY_COMPARE_WITH_TIMEOUT(right.client.bytesAvailable() + firstByte.size(), forward.size(), 15000);
    QCOMPARE(firstByte + right.client.readAll(), forward);
    QCOMPARE(messagesA.size(), 1);
    QCOMPARE(messagesB.size(), 1);
    QVERIFY(failedA.isEmpty() && failedB.isEmpty());

    left.client.abort();
    QTRY_COMPARE(right.client.state(), QAbstractSocket::UnconnectedState);
    QTRY_VERIFY(left.accepted.isNull() && right.accepted.isNull());
    QCOMPARE(failedA.size(), 1);
    QCOMPARE(failedB.size(), 1);
  }

  void connectingLoopback()
  {
    Loopback wire, left;
    QVERIFY(wire.open() && left.open());
    SecureChannel a(&wire.client, true), b(wire.accepted, false);
    QSignalSpy readyA(&a, &SecureChannel::ready), readyB(&b, &SecureChannel::ready);
    QVERIFY(b.startTrusted(m_b, {m_pinA}));
    QVERIFY(a.startTrusted(m_a, {m_pinB}));
    QTRY_COMPARE(readyA.size(), 1);
    QTRY_COMPARE(readyB.size(), 1);
    QTcpServer core;
    core.setProxy(QNetworkProxy::NoProxy);
    QVERIFY(core.listen(QHostAddress::LocalHost, 0));
    auto *local = new QTcpSocket(&core);
    local->setProxy(QNetworkProxy::NoProxy);
    local->connectToHost(QHostAddress::LocalHost, core.serverPort());
    QVERIFY(b.forwardLoopback(local));
    QVERIFY(a.forwardLoopback(left.accepted));
    QCOMPARE(left.client.write("hello"), 5);
    QTRY_VERIFY(core.hasPendingConnections());
    auto *target = core.nextPendingConnection();
    QTRY_COMPARE(target->bytesAvailable(), 5);
    QCOMPARE(target->readAll(), "hello");
    wire.client.abort();
    QTRY_COMPARE(target->state(), QAbstractSocket::UnconnectedState);
    QTRY_COMPARE(left.client.state(), QAbstractSocket::UnconnectedState);
  }
};

QTEST_GUILESS_MAIN(SecureStreamTests)
#include "SecureStreamTests.moc"
