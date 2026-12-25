/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/Transfers.h"
#include "net/SecureUtils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSslCertificate>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace deskflow::gui;

class TransfersTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase()
  {
    QVERIFY(m_dir.isValid());
    for (const auto &path : {m_client, m_server}) {
      deskflow::generatePemSelfSignedCert(path);
      QVERIFY(!QSslCertificate::fromPath(path).isEmpty());
    }
  }

  void refuseUnsafeOffers()
  {
    Transfers receiver;
    for (const auto &name : {"../escape", "..", ".hidden", "a/b", "a\\b", "C:document", "NUL.txt", "a\nb", "b."}) {
      QTcpSocket socket;
      receiver.incoming(
          "remote", new SecureChannel(&socket, false),
          {{"type", "offer"}, {"kind", "file"}, {"name", name}, {"size", 128}}
      );
      QVERIFY(!receiver.active());
    }
    QTcpSocket socket;
    receiver.incoming(
        "remote", new SecureChannel(&socket, false), {{"type", "offer"}, {"kind", "text"}, {"size", 65537}}
    );
    QVERIFY(!receiver.active());
  }

  void folderValidation()
  {
    Transfers receiver;
    const QJsonArray dir{"docs", -1};
    const QJsonArray item{"docs/readme", 0};
    for (const auto &entries :
         {QJsonArray{dir, QJsonArray{"docs/../outside", 0}}, QJsonArray{QJsonArray{"/absolute", 0}},
          QJsonArray{QJsonArray{"drive:escape", 0}}, QJsonArray{item}, QJsonArray{dir, item, item},
          QJsonArray{dir, item, QJsonArray{"docs/README", 0}}, QJsonArray{dir, QJsonArray{"docs/too-large", 1}}}) {
      QTcpSocket socket;
      receiver.incoming(
          "remote", new SecureChannel(&socket, false),
          {{"type", "offer"}, {"kind", "folder"}, {"name", "project"}, {"size", 0}, {"items", entries}}
      );
      QVERIFY(!receiver.active());
    }
#ifdef Q_OS_UNIX
    QTemporaryDir directory;
    QVERIFY(QFile::link(m_client, directory.filePath("link")));
    Transfers sender;
    sender.sendFile("peer", QUrl::fromLocalFile(directory.path()));
    QVERIFY(!sender.active());
    QVERIFY(!sender.error().isEmpty());
#endif
  }

  void localErrors()
  {
    Transfers sender;
    QSignalSpy requests(&sender, &Transfers::openChannel);
    sender.sendFile("host", QUrl::fromLocalFile(m_dir.filePath("nonexistent")));
    QVERIFY(!sender.error().isEmpty());
    sender.sendText("host", QString(65537, 'x'));
    QCOMPARE(requests.size(), 0);

    sender.sendText("host", "first");
    sender.cancel();
    sender.sendText("host", "second");
    QCOMPARE(requests.size(), 2);
    sender.failed(requests.first().at(1).toULongLong(), "old");
    QVERIFY(sender.active());
    sender.failed(requests.last().at(1).toULongLong(), "new");
    QVERIFY(!sender.active());
    QCOMPARE(sender.error(), "new");
  }

  void loopback_data()
  {
    QTest::addColumn<QString>("operation");
    for (const auto *operation :
         {"file", "empty", "text", "clipboard", "reject", "cancel", "collision", "lateCollision", "disconnect",
          "folder", "folderCancel", "folderCollision", "folderLink"})
      QTest::newRow(operation) << QString(operation);
  }

  void loopback()
  {
    QFETCH(QString, operation);
    QTemporaryDir destination;
    QVERIFY(destination.isValid());
    const bool folder = operation.startsWith("folder");
    const bool clipboard = operation == "clipboard";
    const auto name = folder      ? QStringLiteral("project")
                      : clipboard ? QStringLiteral("Clipboard.html.txt")
                                  : QStringLiteral("document.bin");
    const auto file = destination.filePath(name);
    const auto data = operation == "empty" ? QByteArray()
                      : clipboard          ? QByteArray("<b>") + QByteArray(38000, 'x') + QByteArray("</b>")
                                           : QByteArray(38000, '\0') + QByteArray("tail");
    QTemporaryDir input;
    QVERIFY(input.isValid());
    if (folder) {
      QVERIFY(QDir(input.path()).mkpath("project/docs/empty"));
      QFile extra(input.filePath("project/first"));
      QVERIFY(extra.open(QIODevice::WriteOnly));
      QCOMPARE(extra.write("hello"), 5);
      QFile empty(input.filePath("project/docs/zero"));
      QVERIFY(empty.open(QIODevice::WriteOnly));
    }
    QFile source(input.filePath(folder ? "project/docs/文件.bin" : name));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(data), data.size());
    source.close();

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QTcpSocket client;
    Transfers sender, receiver;
    connect(&server, &QTcpServer::newConnection, &receiver, [&] {
      auto *channel = new SecureChannel(server.nextPendingConnection(), false);
      connect(
          channel, &SecureChannel::message, &receiver,
          [&, channel](const QByteArray &bytes) {
            receiver.incoming("desktop", channel, QJsonDocument::fromJson(bytes).object());
          },
          Qt::SingleShotConnection
      );
      QVERIFY(channel->startTrusted(m_server, {QSslCertificate::fromPath(m_client).first().toDer()}));
    });
    connect(&sender, &Transfers::openChannel, &client, [&](const QString &, quint64 id) {
      connect(&client, &QTcpSocket::connected, &sender, [&, id] {
        auto *channel = new SecureChannel(&client, true);
        connect(channel, &SecureChannel::ready, &sender, [&, channel, id] { sender.opened(id, channel); });
        QVERIFY(channel->startTrusted(m_client, {QSslCertificate::fromPath(m_server).first().toDer()}));
      });
      client.connectToHost(QHostAddress::LocalHost, server.serverPort());
    });
    const QString text = QStringLiteral("测试\n") + QString(9000, 'a');
    if (operation == "text")
      sender.sendText("peer", text);
    else if (clipboard)
      sender.sendClipboardFile("peer", "html", data);
    else
      sender.sendFile("peer", QUrl::fromLocalFile(input.filePath(name)));
    QTRY_VERIFY(receiver.pending());
    QCOMPARE(receiver.transferred(), 0);
    QVERIFY(receiver.receivedText().isEmpty());
    QVERIFY(!QFileInfo::exists(file));
    const auto createCollision = [&] {
      QFile other(file);
      QVERIFY(other.open(QIODevice::NewOnly | QIODevice::WriteOnly));
      QCOMPARE(other.write("existing"), 8);
    };
    if (operation == "reject") {
      receiver.cancel();
    } else {
      if (operation == "folderLink") {
#ifdef Q_OS_UNIX
        QVERIFY(QFile::remove(source.fileName()));
        QVERIFY(QFile::link(m_client, source.fileName()));
#else
        QVERIFY(QFile::remove(source.fileName()));
#endif
      }
      if (operation == "collision")
        createCollision();
      receiver.accept(QUrl::fromLocalFile(destination.path()));
      if (operation == "collision") {
        QVERIFY(receiver.pending());
        QVERIFY(!receiver.error().isEmpty());
        receiver.cancel();
      } else if (operation == "lateCollision") {
        createCollision();
      } else if (operation == "folderCollision") {
        QVERIFY(QDir().mkdir(file));
      } else if (operation == "cancel" || operation == "folderCancel") {
        receiver.cancel();
      } else if (operation == "disconnect") {
        client.abort();
      }
    }
    QTRY_VERIFY(!receiver.active());
    QTRY_VERIFY(!sender.active());
    QVERIFY(QDir(destination.path()).entryList({"*.deskflow-*"}, QDir::Hidden | QDir::AllEntries).isEmpty());
    if (operation == "folderCollision") {
      QVERIFY(!receiver.error().isEmpty());
      QVERIFY(QDir(file).isEmpty());
    } else if (
        operation == "file" || operation == "empty" || operation == "text" || operation == "folder" || clipboard
    ) {
      QVERIFY2(sender.error().isEmpty(), qPrintable(sender.error()));
      QVERIFY2(receiver.error().isEmpty(), qPrintable(receiver.error()));
      QCOMPARE(receiver.transferred(), receiver.size());
      if (operation == "text") {
        QCOMPARE(receiver.receivedText(), text);
        receiver.dismiss();
        QVERIFY(receiver.receivedText().isEmpty());
      } else if (folder) {
        QVERIFY(QFileInfo(file + "/docs/empty").isDir());
        QVERIFY(QFileInfo(file + "/docs/zero").isFile());
        QFile first(file + "/first");
        QVERIFY(first.open(QIODevice::ReadOnly));
        QCOMPARE(first.readAll(), "hello");
        QFile saved(file + "/docs/文件.bin");
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), data);
      } else {
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), data);
      }
    } else if (operation == "collision" || operation == "lateCollision") {
      QFile saved(file);
      QVERIFY(saved.open(QIODevice::ReadOnly));
      QCOMPARE(saved.readAll(), "existing");
    } else {
      QVERIFY(!QFileInfo::exists(file));
      if (operation == "disconnect")
        QVERIFY(!receiver.error().isEmpty());
    }
  }

private:
  QTemporaryDir m_dir;
  const QString m_client = m_dir.filePath("client.pem");
  const QString m_server = m_dir.filePath("server.pem");
};

QTEST_GUILESS_MAIN(TransfersTests)
#include "TransfersTests.moc"
