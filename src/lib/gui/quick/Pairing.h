/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDeadlineTimer>
#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>
#include <functional>
#include <optional>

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
    return m_attempt.has_value();
  }
  QList<Peer> peers() const
  {
    return m_peers;
  }
  Peer peer(const QString &host) const;
  bool pair(const QString &host, quint16 port, const QString &code);
  bool request(const QString &host, const QJsonObject &command);
  bool forget(const QString &host);
  void cancelInputRequest();
  void rotate();

  // A callback only changes who opens TCP. The original initiator still
  // verifies the code or certificate as a TLS client.
  using RequestCallback = std::function<bool(const QHostAddress &, quint16, const QByteArray &)>;
  void setCallbackRequester(RequestCallback requester)
  {
    m_requestCallback = std::move(requester);
  }
  void respondToCallback(const QHostAddress &host, quint16 port, const QByteArray &nonce);

Q_SIGNALS:
  void changed();
  void progress(const QString &message);
  void diagnostic(const QString &level, const QString &message);
  void endpointUnreachable(quint16 port);
  void paired(const QString &name, const QString &host);
  void error(const QString &text);
  void authenticated(const Peer &peer, SecureChannel *channel, const QJsonObject &request);
  void response(const Peer &peer, const QJsonObject &response);
  void opened(SecureChannel *channel);
  void inputOpened(const Peer &peer, SecureChannel *channel);

private:
  enum class Stage
  {
    Connecting,
    Greeting,
    Code,
    Certificate,
    Identity,
    Saving,
    Command,
    Finished
  };
  struct Session
  {
    Stage stage;
    quint16 port;
    bool received = false;
  };
  static QString stageName(Stage stage);
  void advance(QTcpSocket *socket, Stage stage);
  void finish(QTcpSocket *socket, const QString &message, bool success, const QString &detail = {});
  void networkFailure(QTcpSocket *socket, QAbstractSocket::SocketError code);
  SecureChannel *makeChannel(QTcpSocket *socket, bool client);
  struct Attempt
  {
    Peer peer;
    QString password;
    QJsonObject command;
    QByteArray nonce;
    QDeadlineTimer deadline;
  };
  void accept(QTcpSocket *socket, bool returning = false);
  void acceptCallback(QTcpSocket *socket);
  bool tryCallback(QTcpSocket *socket, QAbstractSocket::SocketError error);
  void startClientChannel(QTcpSocket *socket);
  bool connectTo(Peer peer, const QString &password, const QJsonObject &command);
  void watch(QTcpSocket *socket, quint16 port);
  void release(QTcpSocket *socket, const QString &reason, const QString &detail = {});
  QJsonObject identity() const;
  QString identityError(const QJsonObject &identity, const QString &host, QList<Peer> &peers) const;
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
  RequestCallback m_requestCallback;
  std::optional<Attempt> m_attempt;
  QPointer<QTcpSocket> m_outgoing;
  QHash<QTcpSocket *, Session> m_sessions;
};

} // namespace deskflow::gui
