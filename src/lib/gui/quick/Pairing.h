/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDeadlineTimer>
#include <QHostAddress>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>

namespace deskflow::gui {
class SecureChannel;

class Pairing : public QObject
{
  Q_OBJECT

public:
  struct Peer
  {
    QString name;
    QString host;
    quint16 port = 0;
    QByteArray certificate;
    QByteArray fingerprint() const;
    bool operator==(const Peer &) const = default;
  };

  explicit Pairing(const QString &directory);
  ~Pairing() override;
  bool listen(
      const QString &name, const QString &pemPath, const QHostAddress &address = QHostAddress::AnyIPv4,
      quint16 port = 24802
  );
  void stop();
  quint16 port() const;
  QString code() const;
  bool busy() const
  {
    return !m_outgoing.isNull();
  }
  QList<Peer> peers() const
  {
    return m_peers;
  }
  Peer peer(const QString &host) const;
  bool pair(const QString &host, quint16 port, const QString &code);
  bool request(const QString &host, const QJsonObject &command);
  bool forget(const QString &host);
  void rotate();

Q_SIGNALS:
  void changed();
  void progress(const QString &message);
  void paired(const QString &name, const QString &host);
  void error(const QString &text);
  void authenticated(const Peer &peer, SecureChannel *channel, const QJsonObject &request);
  void response(const Peer &peer, const QJsonObject &response);
  void opened(SecureChannel *channel);

private:
  void accept(QTcpSocket *socket);
  bool connectTo(Peer peer, const QString &password, const QJsonObject &command);
  void watch(QTcpSocket *socket);
  void release(QTcpSocket *socket, const QString &reason);
  QJsonObject identity() const;
  bool validate(const QJsonObject &identity, const QString &host, QList<Peer> &peers) const;
  void exchangeIdentity(
      QTcpSocket *socket, SecureChannel *channel, const QJsonObject &identity, const QString &expectedCode = {}
  );
  bool save(const QList<Peer> &peers);
  bool fail(const QString &text);

  QTcpServer m_listener;
  QTimer m_expiry;
  QDeadlineTimer m_deadline;
  QString m_directory;
  QString m_pemPath;
  QString m_name;
  QByteArray m_certificate;
  QList<Peer> m_peers;
  QString m_code;
  int m_attempts = 0;
  QPointer<QTcpSocket> m_outgoing;
  QSet<QTcpSocket *> m_sessions;
};

} // namespace deskflow::gui
