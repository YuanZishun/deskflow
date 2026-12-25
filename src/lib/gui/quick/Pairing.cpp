/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "Pairing.h"

#include "QuickController.h"
#include "SecureChannel.h"
#include "net/FingerprintDatabase.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslCertificate>
#include <QTcpSocket>
#include <memory>

namespace deskflow::gui {
namespace {
constexpr auto kPort = 24802;
constexpr auto kMaxPeers = 32;
constexpr auto kMaxAttempts = 5;
constexpr auto kLifetime = 5 * 60 * 1000;
constexpr auto kPair = 'P';
constexpr auto kTrusted = 'T';

QByteArray packet(const QJsonObject &object)
{
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool current(const QByteArray &der)
{
  const QSslCertificate certificate(der, QSsl::Der);
  const auto now = QDateTime::currentDateTimeUtc();
  return !certificate.isNull() && certificate.expiryDate() > now && certificate.effectiveDate() <= now;
}

Pairing::Peer parse(const QJsonObject &data, const QString &host)
{
  const int port = data.value("port").toInt();
  const auto der =
      QByteArray::fromBase64(data.value("cert").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
  const auto name = data.value("name").toString();
  const QSslCertificate cert(der, QSsl::Der);
  if (!QuickController::validName(name) || !QuickController::validAddress(host) || port < 1 || port > 65535 ||
      cert.isNull() || cert.toDer() != der)
    return {};
  return {name, host, static_cast<quint16>(port), der};
}

bool stage(QSaveFile &file, const QList<Pairing::Peer> &peers)
{
  QJsonArray rows;
  for (const auto &entry : peers) {
    rows.append(
        QJsonObject{
            {"host", entry.host},
            {"name", entry.name},
            {"port", entry.port},
            {"cert", QString::fromLatin1(entry.certificate.toBase64())}
        }
    );
  }
  const auto data = QJsonDocument(rows).toJson(QJsonDocument::Compact);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.flush();
}

bool removeTrust(const QString &path, const QByteArray &digest)
{
  if (!QFile::exists(path))
    return true;
  QFile original(path);
  if (!original.open(QIODevice::ReadOnly))
    return false;
  QSaveFile output(path);
  if (!output.open(QIODevice::WriteOnly))
    return false;
  const Fingerprint match{QCryptographicHash::Sha256, digest};
  while (!original.atEnd()) {
    const auto line = original.readLine();
    if (Fingerprint::fromDbLine(QString::fromUtf8(line).trimmed()) != match && output.write(line) != line.size())
      return false;
  }
  original.close();
  return original.error() == QFile::NoError && output.commit();
}
} // namespace

QByteArray Pairing::Peer::fingerprint() const
{
  return QCryptographicHash::hash(certificate, QCryptographicHash::Sha256);
}

Pairing::Pairing(const QString &directory) : m_directory(directory)
{
  // Accept connections on the local interface, never via a SOCKS BIND request.
  m_listener.setProxy(QNetworkProxy::NoProxy);
  m_expiry.setSingleShot(true);
  m_expiry.setTimerType(Qt::PreciseTimer);
  m_expiry.setInterval(kLifetime);
  connect(&m_expiry, &QTimer::timeout, this, &Pairing::rotate);
  connect(&m_listener, &QTcpServer::newConnection, this, [this] {
    while (auto *socket = m_listener.nextPendingConnection()) {
      if (m_sessions.size() >= 8)
        socket->deleteLater();
      else
        accept(socket);
    }
  });
  QFile file(m_directory + "/paired.json");
  if (file.open(QIODevice::ReadOnly)) {
    const auto rows = QJsonDocument::fromJson(file.read(512 * 1024)).array();
    for (const auto &row : rows) {
      const auto entry = parse(row.toObject(), row.toObject().value("host").toString());
      if (entry.port && m_peers.size() < kMaxPeers)
        m_peers.append(entry);
    }
  }
}

Pairing::~Pairing()
{
  blockSignals(true);
  stop();
}

bool Pairing::listen(const QString &name, const QString &pemPath, const QHostAddress &address, quint16 port)
{
  stop();
  const auto certificate = QSslCertificate::fromPath(pemPath).value(0).toDer();
  if (!current(certificate) || !QuickController::validName(name))
    return fail(tr("无法使用本机身份，请检查设备名称和证书。"));
  m_name = name;
  m_pemPath = pemPath;
  m_certificate = certificate;
  if (address.isNull())
    return true;
  if (!m_listener.listen(address, port))
    return fail(tr("无法监听配对端口 · %1").arg(m_listener.errorString()));
  rotate();
  return true;
}

void Pairing::stop()
{
  m_listener.close();
  m_expiry.stop();
  m_code.clear();
  m_certificate.clear();
  m_pemPath.clear();
  m_name.clear();
  const auto sockets = std::exchange(m_sessions, {});
  m_outgoing.clear();
  for (auto *socket : sockets) {
    socket->abort();
    socket->deleteLater();
  }
  Q_EMIT changed();
}

quint16 Pairing::port() const
{
  return m_listener.isListening() ? m_listener.serverPort() : 0;
}

QString Pairing::code() const
{
  return m_expiry.isActive() && !m_deadline.hasExpired() && m_attempts < kMaxAttempts ? m_code : QString();
}

void Pairing::rotate()
{
  if (!m_listener.isListening())
    return;
  const auto previous = m_code;
  do {
    m_code = QString::number(QRandomGenerator::system()->bounded(1000000)).rightJustified(6, '0');
  } while (previous == m_code);
  m_attempts = 0;
  m_deadline = QDeadlineTimer(kLifetime, Qt::PreciseTimer);
  m_expiry.start();
  Q_EMIT changed();
}

Pairing::Peer Pairing::peer(const QString &host) const
{
  for (const auto &entry : m_peers) {
    if (entry.host == host)
      return entry;
  }
  return {};
}

QJsonObject Pairing::identity() const
{
  return {
      {"type", "deskflow-pair-v1"},
      {"name", m_name},
      {"cert", QString::fromLatin1(m_certificate.toBase64())},
      {"port", port() ? port() : kPort}
  };
}

bool Pairing::save(const QList<Peer> &peers)
{
  QSaveFile file(m_directory + "/paired.json");
  if (!stage(file, peers) || !file.commit())
    return false;
  m_peers = peers;
  Q_EMIT changed();
  return true;
}

bool Pairing::validate(const QJsonObject &data, const QString &host, QList<Peer> &peers) const
{
  if (data.value("type") != "deskflow-pair-v1")
    return false;
  const auto entry = parse(data, host);
  if (!entry.port || !current(entry.certificate) || entry.certificate == m_certificate ||
      entry.name.compare(m_name, Qt::CaseInsensitive) == 0)
    return false;
  peers = m_peers;
  for (const auto &known : m_peers) {
    if (known.certificate == entry.certificate)
      peers.removeAll(known);
    else if (known.host == entry.host || known.name.compare(entry.name, Qt::CaseInsensitive) == 0)
      return false; // Require explicit revocation before replacing any prior identity.
  }
  if (peers.size() >= kMaxPeers)
    return false;
  peers.append(entry);
  return true;
}

void Pairing::exchangeIdentity(
    QTcpSocket *socket, SecureChannel *channel, const QJsonObject &object, const QString &expectedCode
)
{
  const bool initiating = expectedCode.isEmpty();
  const auto host = socket->peerAddress().toString();
  const auto before = m_peers;
  QList<Peer> peers;
  auto file = std::make_shared<QSaveFile>(m_directory + "/paired.json");
  const auto reject = [this, channel, initiating](const QString &reason) {
    qInfo("Deskflow pairing: %s rejected identity exchange", initiating ? "initiator" : "receiver");
    if (initiating) {
      m_outgoing.clear();
      fail(reason);
    } else {
      channel->write(packet({{"type", "rejected"}}));
    }
    channel->close();
  };
  if (initiating && object.value("type") == "rejected")
    return reject(tr("对方未能保存配对，请核对两端设备名称、原配对记录和写入权限。"));
  if (!validate(object, host, peers))
    return reject(tr("配对被拒绝，请检查设备是否重名或证书已变更。更换设备需先取消旧配对。"));
  if (!stage(*file, peers))
    return reject(tr("无法保存配对记录，请检查写入权限。"));

  // Exchange automatic acknowledgements over the same authenticated channel.
  // Closing before confirmation discards the temporary file on either side.
  connect(
      channel, &SecureChannel::message, this,
      [this, socket, channel, file, initiating, host, before, peers, expectedCode, reject](const QByteArray &raw) {
        if (initiating && m_outgoing != socket)
          return channel->close();
        const auto message = QJsonDocument::fromJson(raw).object();
        if (message.value("type") != (initiating ? "saved" : "confirm") || before != m_peers ||
            (!initiating && (m_code != expectedCode || m_deadline.hasExpired())))
          return reject(tr("配对信息已失效，请使用对方最新的设备码重试。"));
        if (!file->commit())
          return reject(tr("配对记录写入失败。请检查写入权限，并在对方设备移除本机后重试。"));
        m_peers = peers;
        if (!initiating && !channel->write(packet({{"type", "saved"}}))) {
          if (!save(before))
            fail(tr("无法回退配对记录，请取消本次配对。"));
          return channel->close();
        }
        qInfo("Deskflow pairing: %s saved identity", initiating ? "initiator" : "receiver");
        if (initiating) {
          m_outgoing.clear();
          Q_EMIT paired(peer(host).name, host);
          Q_EMIT changed();
        } else {
          rotate();
        }
        channel->close();
      },
      Qt::SingleShotConnection
  );
  if (initiating)
    Q_EMIT progress(tr("正在确认配对记录…"));
  if (!channel->write(packet(initiating ? QJsonObject{{"type", "confirm"}} : identity())))
    channel->close();
}

bool Pairing::forget(const QString &host)
{
  const auto entry = peer(host);
  if (!entry.port)
    return false;
  if (!removeTrust(m_directory + "/trusted-servers", entry.fingerprint()) ||
      !removeTrust(m_directory + "/trusted-clients", entry.fingerprint()))
    return fail(tr("无法更新信任库，请检查写入权限。"));
  auto peers = m_peers;
  peers.removeAll(entry);
  if (!save(peers))
    return fail(tr("无法保存配对记录。"));
  const auto sockets = m_sessions;
  for (auto *socket : sockets)
    release(socket, tr("配对已取消。"));
  return true;
}

void Pairing::release(QTcpSocket *socket, const QString &reason)
{
  if (!m_sessions.remove(socket))
    return;
  const bool outgoing = m_outgoing == socket;
  if (outgoing)
    m_outgoing.clear();
  socket->deleteLater();
  if (socket->state() != QAbstractSocket::UnconnectedState)
    socket->abort();
  if (outgoing) {
    qInfo("Deskflow pairing: outgoing request ended before confirmation (socket error %d)", int(socket->error()));
    fail(reason);
  }
}

void Pairing::watch(QTcpSocket *socket)
{
  m_sessions.insert(socket);
  socket->setReadBufferSize(64 * 1024);
  connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
    release(socket, tr("认证失败，请检查设备码是否正确、已过期或设备身份已变更。"));
  });
  connect(socket, &QTcpSocket::errorOccurred, this, [this, socket](QAbstractSocket::SocketError error) {
    if (error == QAbstractSocket::ConnectionRefusedError)
      release(socket, tr("对方拒绝连接，请检查目标地址、允许被发现和配对端口。"));
    else if (error == QAbstractSocket::UnsupportedSocketOperationError)
      release(socket, tr("当前网络或代理不支持该连接，请输入对方的局域网 IPv4 地址。"));
    else if (error != QAbstractSocket::RemoteHostClosedError)
      release(socket, tr("无法联系对方 · %1").arg(socket->errorString()));
  });
  QTimer::singleShot(12000, socket, [this, socket] {
    if (!socket->property("transferring").toBool())
      release(socket, tr("连接超时，请检查对方是否在线。"));
  });
}

void Pairing::accept(QTcpSocket *socket)
{
  watch(socket);
  connect(
      socket, &QTcpSocket::readyRead, this,
      [this, socket] {
        const auto mode = socket->read(1);
        const bool pairing = mode == QByteArray(1, kPair);
        const auto password = code();
        if (!current(m_certificate)) {
          socket->abort();
          return;
        }
        if (pairing && !password.isEmpty()) {
          qInfo("Deskflow pairing: incoming authentication started");
          if (++m_attempts == kMaxAttempts) {
            Q_EMIT changed();
            connect(socket, &QTcpSocket::disconnected, this, [this, password] {
              if (m_code == password && m_attempts >= kMaxAttempts && !busy())
                fail(tr("配对尝试已达上限，请等待设备码自动刷新。"));
            });
          }
        } else if (mode != QByteArray(1, kTrusted) || m_peers.isEmpty()) {
          socket->abort();
          return;
        }
        auto *channel = new SecureChannel(socket, false);
        connect(
            channel, &SecureChannel::ready, this, [this, socket, channel, pairing, password](const QByteArray &der) {
              connect(
                  channel, &SecureChannel::message, this,
                  [this, socket, channel, pairing, password, der](const QByteArray &raw) {
                    const auto object = QJsonDocument::fromJson(raw).object();
                    const auto host = socket->peerAddress().toString();
                    if (pairing) {
                      if (m_deadline.hasExpired() || m_code != password)
                        return channel->close();
                      return exchangeIdentity(socket, channel, object, password);
                    }
                    const auto remote = peer(host);
                    if (!remote.port || remote.certificate != der || !current(der) || object.isEmpty()) {
                      channel->close();
                      return;
                    }
                    if (object.value("type") == "offer")
                      socket->setProperty("transferring", true);
                    Q_EMIT authenticated(remote, channel, object);
                  },
                  Qt::SingleShotConnection
              );
            }
        );
        QList<QByteArray> pins;
        if (!pairing) {
          for (const auto &known : m_peers) {
            if (current(known.certificate))
              pins.append(known.certificate);
          }
        }
        if (!(pairing ? channel->startPairing(password.toLatin1()) : channel->startTrusted(m_pemPath, pins)))
          channel->close();
      },
      Qt::SingleShotConnection
  );
}

bool Pairing::fail(const QString &text)
{
  Q_EMIT error(text);
  Q_EMIT changed();
  return false;
}

bool Pairing::pair(const QString &host, quint16 port, const QString &password)
{
  if (password.size() != 6 || password.contains(QRegularExpression("[^0-9]")))
    return fail(tr("设备码应为六位数字。"));
  if (password == code())
    return fail(tr("这是本机设备码，请输入对方的设备码。"));
  return connectTo({{}, host, port, {}}, password, {});
}

bool Pairing::request(const QString &host, const QJsonObject &command)
{
  const auto remote = peer(host);
  if (!remote.port)
    return fail(tr("请先配对。"));
  if (!current(remote.certificate))
    return fail(tr("对方证书已失效，请取消配对后重新验证。"));
  return connectTo(remote, {}, command);
}

bool Pairing::connectTo(Peer remote, const QString &password, const QJsonObject &command)
{
  if (busy())
    return fail(tr("请等待当前请求结束。"));
  if (!remote.port || !QuickController::validAddress(remote.host) ||
      QHostAddress(remote.host).protocol() == QAbstractSocket::IPv6Protocol)
    return fail(tr("请输入对方的局域网 IPv4 地址或主机名。"));
  if (!current(m_certificate))
    return fail(tr("本机证书不可用，请检查系统时间和证书有效期。"));

  auto *socket = new QTcpSocket(this);
  // Desktop HTTP proxies cannot carry this peer protocol. Some Qt backends
  // also ignore CIDR entries in NO_PROXY. Scope the choice to this socket:
  // non-local DNS names and public addresses keep the configured proxy policy.
  const QHostAddress ip(remote.host);
  if (ip.isPrivateUse() || ip.isLoopback() || ip.isLinkLocal() ||
      (ip.isNull() && (!remote.host.contains('.') || remote.host.endsWith(".local", Qt::CaseInsensitive))))
    socket->setProxy(QNetworkProxy::NoProxy);
  m_outgoing = socket;
  watch(socket);
  connect(socket, &QTcpSocket::connected, this, [this, socket, remote, password, command] {
    const bool pairing = !password.isEmpty();
    qInfo("Deskflow pairing: TCP connected, starting %s", pairing ? "code verification" : "peer authentication");
    Q_EMIT progress(pairing ? tr("正在验证设备码…") : tr("正在验证已配对设备…"));
    if (socket->write(QByteArray(1, pairing ? kPair : kTrusted)) != 1)
      return release(socket, tr("连接中断，请重新连接。"));
    auto *channel = new SecureChannel(socket, true);
    connect(channel, &SecureChannel::ready, this, [this, socket, channel, pairing, command] {
      if (!pairing && command.value("type") == "offer") {
        m_outgoing.clear();
        socket->setProperty("transferring", true);
        Q_EMIT changed();
        Q_EMIT opened(channel);
        return;
      }
      qInfo("Deskflow pairing: authenticated channel ready");
      Q_EMIT progress(pairing ? tr("正在交换设备信息…") : tr("等待对方响应…"));
      if (!channel->write(packet(pairing ? identity() : command)))
        channel->close();
    });
    connect(
        channel, &SecureChannel::message, this,
        [this, socket, channel, remote, pairing](const QByteArray &data) {
          if (m_outgoing != socket)
            return;
          const auto result = QJsonDocument::fromJson(data).object();
          if (pairing)
            return exchangeIdentity(socket, channel, result);
          m_outgoing.clear();
          channel->close();
          if (result.isEmpty()) {
            fail(tr("对方返回了无效响应。"));
            return;
          }
          Q_EMIT response(remote, result);
          Q_EMIT changed();
        },
        Qt::SingleShotConnection
    );
    if (!(pairing ? channel->startPairing(password.toLatin1())
                  : channel->startTrusted(m_pemPath, {remote.certificate})))
      channel->close();
  });
  // connectToHost can fail synchronously. Publish busy before dispatching,
  // so even immediate errors have an observable start and terminal state.
  qInfo("Deskflow pairing: starting outgoing %s", password.isEmpty() ? "request" : "pairing");
  Q_EMIT progress(tr("正在联系对方…"));
  Q_EMIT changed();
  if (m_outgoing == socket)
    socket->connectToHost(remote.host, remote.port, QIODevice::ReadWrite, QAbstractSocket::IPv4Protocol);
  return m_outgoing == socket;
}

} // namespace deskflow::gui
