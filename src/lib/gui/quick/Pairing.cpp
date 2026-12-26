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
#include <QUuid>
#include <memory>

namespace deskflow::gui {
namespace {
constexpr auto kPort = 24802;
constexpr auto kMaxPeers = 32;
constexpr auto kMaxAttempts = 5;
constexpr auto kLifetime = 5 * 60 * 1000;
constexpr auto kPair = 'P';
constexpr auto kTrusted = 'T';
constexpr auto kCallback = 'R';
constexpr auto kCallbackWaitMs = 6000;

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
      if (m_sessions.size() >= 8) {
        Q_EMIT diagnostic("warning", tr("接收端连接数已达上限，拒绝新请求。"));
        socket->abort();
        socket->deleteLater();
      } else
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
    return fail(tr("无法监听配对端口 TCP %1（Qt 错误 %2）。").arg(port).arg(int(m_listener.serverError())));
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
  m_attempt.reset();
  for (auto *socket : sockets.keys()) {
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

QString Pairing::identityError(const QJsonObject &data, const QString &host, QList<Peer> &peers) const
{
  if (data.value("type") != "deskflow-pair-v1")
    return tr("对方返回了不兼容的配对消息，请检查双方版本。");
  const auto entry = parse(data, host);
  if (!entry.port)
    return tr("对方的设备信息或证书格式无效。");
  if (!current(entry.certificate))
    return tr("对方证书不在有效期内，请核对两台电脑的系统时间和证书有效期。");
  if (entry.certificate == m_certificate)
    return tr("对方与本机使用相同的证书，请检查设备身份。");
  if (entry.name.compare(m_name, Qt::CaseInsensitive) == 0)
    return tr("两台电脑的设备名称相同，请修改其中一台后重试。");
  peers = m_peers;
  for (const auto &known : m_peers) {
    if (known.certificate == entry.certificate)
      peers.removeAll(known);
    else if (known.host == entry.host || known.name.compare(entry.name, Qt::CaseInsensitive) == 0)
      return tr("已有同名或同地址的其他设备。更换设备前请核实身份并取消旧配对。");
  }
  if (peers.size() >= kMaxPeers)
    return tr("已达到可配对设备数量上限。");
  peers.append(entry);
  return {};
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
  const auto reject = [this, socket, channel, initiating](const QString &reason) {
    finish(socket, reason, false);
    if (!initiating)
      channel->write(packet({{"type", "rejected"}}));
    channel->close();
  };
  if (initiating && object.value("type") == "rejected")
    return reject(tr("对方拒绝了设备信息，请在对方查看设备名称、证书和配对记录的诊断。"));
  if (const auto reason = identityError(object, host, peers); !reason.isEmpty())
    return reject(reason);
  advance(socket, Stage::Saving);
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
        if (initiating && message.value("type") == "rejected")
          return reject(tr("对方未确认配对记录，请在对方检查设备码有效期和写入权限。"));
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
        finish(socket, tr("设备身份已保存，配对成功。"), true);
        if (initiating) {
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

void Pairing::cancelInputRequest()
{
  // The keyboard process has abandoned this attempt. Never cancel an
  // independent pairing, role negotiation or transfer on its behalf.
  if (!m_attempt || m_attempt->command.value("type") != "input-v1")
    return;
  auto *socket = m_outgoing.data();
  m_outgoing.clear();
  m_attempt.reset();
  if (socket) {
    m_sessions.remove(socket);
    socket->deleteLater();
    socket->abort();
  }
  Q_EMIT diagnostic("info", tr("已取消尚未建立的备用键鼠通道。"));
  Q_EMIT changed();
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
  if (m_attempt && m_outgoing.isNull()) {
    m_attempt.reset();
    fail(tr("已取消回连请求。"));
  }
  const auto sockets = m_sessions.keys();
  for (auto *socket : sockets)
    release(socket, tr("配对已取消。"));
  return true;
}

QString Pairing::stageName(Stage stage)
{
  switch (stage) {
  case Stage::Connecting:
    return tr("建立连接");
  case Stage::Greeting:
    return tr("接收请求");
  case Stage::Code:
    return tr("设备码握手");
  case Stage::Certificate:
    return tr("证书验证");
  case Stage::Identity:
    return tr("交换设备信息");
  case Stage::Saving:
    return tr("保存配对记录");
  case Stage::Command:
    return tr("已配对设备请求");
  case Stage::Finished:
    return {};
  }
  return {};
}

void Pairing::advance(QTcpSocket *socket, Stage stage)
{
  auto it = m_sessions.find(socket);
  if (it == m_sessions.end() || it->stage == Stage::Finished)
    return;
  it->stage = stage;
  Q_EMIT diagnostic(
      "info",
      tr("%1 · TCP %2 · %3").arg(m_outgoing == socket ? tr("发起端") : tr("接收端")).arg(it->port).arg(stageName(stage))
  );
}

// Mark the request terminal before invoking any slot or closing a socket.
// A handed-off transfer owns its own timeout and error reporting.
void Pairing::finish(QTcpSocket *socket, const QString &message, bool success, const QString &detail)
{
  auto it = m_sessions.find(socket);
  if (it == m_sessions.end() || it->stage == Stage::Finished)
    return;
  const auto stage = std::exchange(it->stage, Stage::Finished);
  const bool outgoing = m_outgoing == socket;
  if (outgoing) {
    m_outgoing.clear();
    m_attempt.reset();
  }
  const auto text = tr("%1（TCP %2）· %3").arg(stageName(stage)).arg(it->port).arg(message);
  Q_EMIT diagnostic(
      success    ? "info"
      : outgoing ? "error"
                 : "warning",
      (outgoing ? tr("发起端 · ") : tr("接收端 · ")) + text + detail
  );
  if (outgoing && !success) {
    Q_EMIT error(text);
    Q_EMIT changed();
  }
}

void Pairing::release(QTcpSocket *socket, const QString &reason, const QString &detail)
{
  finish(socket, reason, false, detail);
  if (!m_sessions.remove(socket))
    return;
  socket->deleteLater();
  if (socket->state() != QAbstractSocket::UnconnectedState)
    socket->abort();
}

void Pairing::networkFailure(QTcpSocket *socket, QAbstractSocket::SocketError code)
{
  const auto it = m_sessions.constFind(socket);
  if (it == m_sessions.cend())
    return;
  const bool received = it->received;
  if (m_outgoing == socket && !received && tryCallback(socket, code))
    return;
  QString reason;
  if (code == QAbstractSocket::SocketTimeoutError)
    reason = tr("连接超时。");
  else if (code == QAbstractSocket::ConnectionRefusedError)
    reason = tr("对方拒绝了连接。");
  else if (code == QAbstractSocket::HostNotFoundError)
    reason = tr("找不到主机，请尝试局域网 IPv4 地址。");
  else if (code == QAbstractSocket::UnsupportedSocketOperationError)
    reason = tr("当前网络或代理不支持此连接。");
  else if (code == QAbstractSocket::NetworkError)
    reason = tr("网络拒绝或中断了连接。");
  else
    reason = tr("连接已断开。");
  if (!received)
    reason += tr("未收到对方数据。");
  if (m_outgoing == socket) {
    if (!received && code != QAbstractSocket::HostNotFoundError &&
        code != QAbstractSocket::UnsupportedSocketOperationError)
      Q_EMIT endpointUnreachable(m_attempt->peer.port);
    reason += tr("请检查对方是否允许被发现、网络和防火墙，或改由对方发起配对。");
  }
  release(socket, reason, tr("（Qt 错误 %1）").arg(int(code)));
}

void Pairing::watch(QTcpSocket *socket, quint16 port)
{
  const auto initial = m_outgoing == socket ? Stage::Connecting : Stage::Greeting;
  m_sessions.insert(socket, {initial, port});
  socket->setReadBufferSize(64 * 1024);
  // A TCP connected signal can precede an immediate network rejection. Only
  // bytes received from the peer are evidence of a response.
  connect(
      socket, &QTcpSocket::readyRead, this,
      [this, socket] {
        auto it = m_sessions.find(socket);
        if (it != m_sessions.end() && socket->bytesAvailable() > 0)
          it->received = true;
      },
      Qt::SingleShotConnection
  );
  connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
    // Give errorOccurred and the TLS decoder a chance to preserve a more
    // specific reason before falling back to an ordinary close.
    QTimer::singleShot(0, socket, [this, socket] { networkFailure(socket, socket->error()); });
  });
  connect(socket, &QTcpSocket::errorOccurred, this, [this, socket](QAbstractSocket::SocketError error) {
    if (error != QAbstractSocket::RemoteHostClosedError)
      networkFailure(socket, error);
  });
  QTimer::singleShot(12000, socket, [this, socket] {
    if (!socket->property("transferring").toBool())
      networkFailure(socket, QAbstractSocket::SocketTimeoutError);
  });
  advance(socket, initial);
}

SecureChannel *Pairing::makeChannel(QTcpSocket *socket, bool client)
{
  auto *channel = new SecureChannel(socket, client);
  connect(channel, &SecureChannel::fault, this, [this, socket](SecureChannel::Failure failure, int code) {
    using enum SecureChannel::Failure;
    const auto it = m_sessions.constFind(socket);
    if (it == m_sessions.cend() || it->stage == Stage::Finished)
      return;
    if (failure != Setup && (!it->received || socket->error() == QAbstractSocket::NetworkError ||
                             socket->error() == QAbstractSocket::RemoteHostClosedError))
      return networkFailure(socket, socket->error());
    QString reason;
    switch (failure) {
    case Setup:
      reason = tr("本机无法初始化安全通道，请检查版本与本机证书。");
      break;
    case Handshake:
      reason = it->stage == Stage::Code ? tr("安全握手未完成，请查看对方最新设备码、尝试次数上限及双方版本。")
                                        : tr("安全握手未完成，请核对双方证书、系统时间和设备身份。");
      break;
    case Certificate:
      reason = tr("对方证书无法验证，请核对系统时间和已配对设备身份。");
      break;
    case Frame:
      reason = tr("对方响应格式不兼容，请检查双方版本。");
      break;
    case Read:
    case Write:
      reason = tr("安全通道读写中断，请检查网络并重试。");
      break;
    }
    release(socket, reason, code ? tr("（Mbed TLS 错误 %1）").arg(code) : QString());
  });
  return channel;
}

void Pairing::accept(QTcpSocket *socket, bool returning)
{
  watch(socket, port());
  connect(
      socket, &QTcpSocket::readyRead, this,
      [this, socket, returning] {
        const auto mode = socket->read(1);
        if (!returning && mode == QByteArray(1, kCallback))
          return acceptCallback(socket);
        const bool pairing = mode == QByteArray(1, kPair);
        const auto password = code();
        if (!current(m_certificate))
          return release(socket, tr("本机证书不可用，请检查系统时间和证书有效期。"));
        if (pairing && !password.isEmpty()) {
          advance(socket, Stage::Code);
          if (++m_attempts == kMaxAttempts) {
            Q_EMIT changed();
            connect(socket, &QTcpSocket::disconnected, this, [this, password] {
              if (m_code == password && m_attempts >= kMaxAttempts && !busy())
                fail(tr("配对尝试已达上限，请等待设备码自动刷新。"));
            });
          }
        } else if (pairing) {
          return release(socket, tr("设备码已过期或尝试次数达到上限，请等待刷新。"));
        } else if (mode == QByteArray(1, kTrusted) && !m_peers.isEmpty()) {
          advance(socket, Stage::Certificate);
        } else {
          return release(socket, tr("无法识别请求或本机没有配对记录。"));
        }
        auto *channel = makeChannel(socket, false);
        connect(
            channel, &SecureChannel::ready, this, [this, socket, channel, pairing, password](const QByteArray &der) {
              advance(socket, pairing ? Stage::Identity : Stage::Command);
              connect(
                  channel, &SecureChannel::message, this,
                  [this, socket, channel, pairing, password, der](const QByteArray &raw) {
                    const auto object = QJsonDocument::fromJson(raw).object();
                    const auto host = socket->peerAddress().toString();
                    if (pairing) {
                      if (m_deadline.hasExpired() || m_code != password)
                        return release(socket, tr("握手期间设备码已刷新，请使用新码重试。"));
                      return exchangeIdentity(socket, channel, object, password);
                    }
                    const auto remote = peer(host);
                    if (!remote.port || remote.certificate != der || !current(der))
                      return release(socket, tr("对方身份与配对记录不符，请核实证书及网络地址。"));
                    if (object.isEmpty())
                      return release(socket, tr("已配对设备的请求格式无效。"));
                    if (object.value("type") == "offer")
                      socket->setProperty("transferring", true);
                    finish(socket, tr("已验证对方身份并接收请求。"), true);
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
        if (!(pairing ? channel->startPairing(password.toLatin1()) : channel->startTrusted(m_pemPath, pins)) &&
            m_sessions.contains(socket) && m_sessions.value(socket).stage != Stage::Finished)
          release(socket, tr("无法初始化安全通道，请检查证书和配对记录。"));
      },
      Qt::SingleShotConnection
  );
}

bool Pairing::fail(const QString &text)
{
  Q_EMIT diagnostic("error", text);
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
  m_attempt = Attempt{remote, password, command, {}, {}};
  m_outgoing = socket;
  watch(socket, remote.port);
  connect(socket, &QTcpSocket::connected, this, [this, socket] { startClientChannel(socket); });
  // If the first SYN is silently dropped, do not wait for the full TCP
  // timeout before accepting a recent offer from this specific peer.
  QTimer::singleShot(1800, socket, [this, socket] {
    if (m_outgoing == socket && socket->state() == QAbstractSocket::ConnectingState)
      tryCallback(socket, QAbstractSocket::SocketTimeoutError);
  });
  // connectToHost can fail synchronously. Publish busy before dispatching,
  // so even immediate errors have an observable start and terminal state.
  Q_EMIT progress(tr("正在联系对方…"));
  Q_EMIT changed();
  if (m_outgoing == socket)
    socket->connectToHost(remote.host, remote.port, QIODevice::ReadWrite, QAbstractSocket::IPv4Protocol);
  return busy();
}

bool Pairing::tryCallback(QTcpSocket *socket, QAbstractSocket::SocketError error)
{
  if (!m_requestCallback || !port() || !m_attempt || m_outgoing != socket || !m_attempt->nonce.isEmpty())
    return false;
  // Never replay an authentication failure, command or identity exchange.
  // A refusal can also arrive immediately after Qt reports Connected.
  if (error != QAbstractSocket::ConnectionRefusedError && error != QAbstractSocket::NetworkError &&
      error != QAbstractSocket::SocketTimeoutError && error != QAbstractSocket::SocketAccessError)
    return false;
  const auto remotePort = m_attempt->peer.port;
  const QHostAddress address(m_attempt->peer.host);
  const auto nonce = QUuid::createUuid().toString(QUuid::Id128).toLatin1();
  if (address.protocol() != QAbstractSocket::IPv4Protocol || !m_requestCallback(address, remotePort, nonce))
    return false;
  if (!m_attempt || m_outgoing != socket)
    return true; // A synchronous stop invalidated this attempt.

  m_attempt->nonce = nonce;
  m_attempt->deadline = QDeadlineTimer(kCallbackWaitMs);
  m_outgoing.clear();
  m_sessions.remove(socket);
  socket->deleteLater();
  socket->abort();
  Q_EMIT diagnostic(
      "warning",
      tr("直连 TCP %1 未收到响应（Qt 错误 %2），已通过发现通道邀请对方回连。").arg(remotePort).arg(int(error))
  );
  Q_EMIT progress(tr("直连未成功，正在等待对方回连…"));
  QTimer::singleShot(kCallbackWaitMs, this, [this, nonce] {
    if (m_attempt && !m_outgoing && m_attempt->nonce == nonce) {
      const auto port = m_attempt->peer.port;
      m_attempt.reset();
      Q_EMIT endpointUnreachable(port);
      fail(tr("直连和回连均未成功。请检查双方网络权限、防火墙或访客网络隔离，并确认局域网允许设备互访。"));
    }
  });
  return true;
}

void Pairing::respondToCallback(const QHostAddress &host, quint16 remotePort, const QByteArray &nonce)
{
  // Discovery has checked the directed answer against our own recent
  // announcement. Never start a session for a hidden or stopped listener.
  static const QRegularExpression token(QStringLiteral(R"(\A[a-f0-9]{32}\z)"));
  if (!port() || !remotePort || m_sessions.size() >= 8 || host.protocol() != QAbstractSocket::IPv4Protocol ||
      host.isMulticast() || host == QHostAddress::AnyIPv4 || host == QHostAddress::Broadcast ||
      !token.match(QString::fromLatin1(nonce)).hasMatch())
    return;
  auto *socket = new QTcpSocket(this);
  socket->setProxy(QNetworkProxy::NoProxy);
  accept(socket, true);
  connect(socket, &QTcpSocket::connected, this, [this, socket, nonce] {
    if (socket->write(QByteArray(1, kCallback) + nonce) != 1 + nonce.size())
      return networkFailure(socket, socket->error());
    Q_EMIT diagnostic("info", tr("回连已建立，等待对方发起安全握手。"));
  });
  Q_EMIT diagnostic("info", tr("收到本次发现的回连邀请，正在连接 TCP %1。").arg(remotePort));
  socket->connectToHost(host, remotePort);
}

void Pairing::acceptCallback(QTcpSocket *socket)
{
  // The short-lived correlation token is not a trust decision. Even a
  // matching return socket must complete the ordinary authenticated exchange.
  const auto handle = [this, socket] {
    if (!m_sessions.contains(socket) || m_outgoing || !m_attempt || m_attempt->nonce.isEmpty() ||
        m_attempt->deadline.hasExpired() || QHostAddress(m_attempt->peer.host) != socket->peerAddress()) {
      release(socket, tr("回连请求不匹配或已过期。"));
      return true;
    }
    if (socket->bytesAvailable() < m_attempt->nonce.size())
      return false;
    if (socket->bytesAvailable() != m_attempt->nonce.size() || socket->read(32) != m_attempt->nonce) {
      release(socket, tr("回连标识不匹配。"));
      return true;
    }
    m_outgoing = socket;
    Q_EMIT diagnostic("info", tr("已收到目标设备回连，继续验证身份。"));
    startClientChannel(socket);
    return true;
  };
  if (!handle()) {
    // A single preface may be split over several TCP segments.
    connect(socket, &QTcpSocket::readyRead, this, [this, socket] { acceptCallback(socket); }, Qt::SingleShotConnection);
  }
}

void Pairing::startClientChannel(QTcpSocket *socket)
{
  if (m_outgoing != socket || !m_attempt)
    return;
  const auto password = m_attempt->password;
  const auto command = m_attempt->command;
  const auto remote = m_attempt->peer;
  const bool pairing = !password.isEmpty();
  advance(socket, pairing ? Stage::Code : Stage::Certificate);
  Q_EMIT progress(pairing ? tr("正在验证设备码…") : tr("正在验证已配对设备…"));
  if (socket->write(QByteArray(1, pairing ? kPair : kTrusted)) != 1)
    return networkFailure(socket, socket->error());
  auto *channel = makeChannel(socket, true);
  connect(channel, &SecureChannel::ready, this, [this, socket, channel, pairing, command] {
    if (!pairing && command.value("type") == "offer") {
      socket->setProperty("transferring", true);
      finish(socket, tr("证书验证成功，投送通道已就绪。"), true);
      Q_EMIT changed();
      Q_EMIT opened(channel);
      return;
    }
    advance(socket, pairing ? Stage::Identity : Stage::Command);
    Q_EMIT progress(pairing ? tr("正在交换设备信息…") : tr("等待对方响应…"));
    if (!channel->write(packet(pairing ? identity() : command)))
      channel->close();
  });
  connect(
      channel, &SecureChannel::message, this,
      [this, socket, channel, remote, pairing, input = command.value("type") == "input-v1"](const QByteArray &data) {
        if (m_outgoing != socket)
          return;
        const auto result = QJsonDocument::fromJson(data).object();
        if (pairing)
          return exchangeIdentity(socket, channel, result);
        if (result.isEmpty())
          return release(socket, tr("对方返回了无效响应。"));
        if (input) {
          if (result.value("type") != "input-v1" || !result.value("accepted").toBool())
            return release(socket, tr("对方未授权备用键鼠通道，请检查对方的共享状态。"));
          finish(socket, tr("已验证备用通道。"), true);
          Q_EMIT inputOpened(remote, channel);
          Q_EMIT changed();
          return;
        }
        finish(socket, tr("已收到对方响应。"), true);
        channel->close();
        Q_EMIT response(remote, result);
        Q_EMIT changed();
      },
      Qt::SingleShotConnection
  );
  if (!(pairing ? channel->startPairing(password.toLatin1())
                : channel->startTrusted(m_pemPath, {remote.certificate})) &&
      m_outgoing == socket)
    release(socket, tr("无法初始化安全通道，请检查证书和配对记录。"));
}

} // namespace deskflow::gui
