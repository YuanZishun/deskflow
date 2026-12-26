/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "SecureChannel.h"

#include <QFile>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QScopedValueRollback>
#include <QTcpSocket>
#include <QTimer>

#include <utility>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>

namespace deskflow::gui {
namespace {
constexpr int kMaxMessage = 12288;
constexpr int kStreamChunk = 8192;
constexpr int kHighWater = 32 * 1024;
constexpr int kReadLimit = 64 * 1024;

bool connectedLoopback(const QTcpSocket &socket)
{
  return socket.state() == QAbstractSocket::ConnectedState && socket.isValid() && socket.peerAddress().isLoopback() &&
         socket.localAddress().isLoopback() && socket.peerPort() && socket.localPort();
}

int receive(void *context, unsigned char *bytes, size_t length)
{
  auto *socket = static_cast<QTcpSocket *>(context);
  if (!socket->bytesAvailable())
    return MBEDTLS_ERR_SSL_WANT_READ;
  const auto count = socket->read(reinterpret_cast<char *>(bytes), static_cast<qint64>(length));
  return count < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : static_cast<int>(count);
}

int sendBytes(void *context, const unsigned char *bytes, size_t length)
{
  auto *socket = static_cast<QTcpSocket *>(context);
  if (socket->bytesToWrite() > 4 * kMaxMessage)
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  const auto count = socket->write(reinterpret_cast<const char *>(bytes), static_cast<qint64>(length));
  return count < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : static_cast<int>(count);
}

const unsigned char *bytes(const QByteArray &data)
{
  return reinterpret_cast<const unsigned char *>(data.constData());
}
} // namespace

struct SecureChannel::State
{
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context rng;
  mbedtls_pk_context key;
  mbedtls_x509_crt local;
  mbedtls_x509_crt peers;
  QList<QByteArray> pins;
  bool initialized;

  explicit State(bool client)
  {
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&config);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&rng);
    mbedtls_pk_init(&key);
    mbedtls_x509_crt_init(&local);
    mbedtls_x509_crt_init(&peers);

    initialized = mbedtls_ctr_drbg_seed(&rng, mbedtls_entropy_func, &entropy, nullptr, 0) == 0 &&
                  mbedtls_ssl_config_defaults(
                      &config, client ? MBEDTLS_SSL_IS_CLIENT : MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                      MBEDTLS_SSL_PRESET_DEFAULT
                  ) == 0;
    mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &rng);
    mbedtls_ssl_conf_min_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
  }

  ~State()
  {
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&config);
    mbedtls_x509_crt_free(&peers);
    mbedtls_x509_crt_free(&local);
    mbedtls_pk_free(&key);
    mbedtls_ctr_drbg_free(&rng);
    mbedtls_entropy_free(&entropy);
  }
};

SecureChannel::SecureChannel(QTcpSocket *socket, bool client)
    : QObject(socket),
      m_state(std::make_unique<State>(client)),
      m_socket(socket)
{
  connect(socket, &QTcpSocket::disconnected, this, [this] {
    if (!m_closed) {
      m_closed = true;
      stopLocal();
      Q_EMIT failed();
    }
  });
}

SecureChannel::~SecureChannel() = default;

bool SecureChannel::startPairing(const QByteArray &password)
{
  static const int suites[] = {MBEDTLS_TLS_ECJPAKE_WITH_AES_128_CCM_8, 0};
  auto &s = *m_state;
  if (m_closed || std::exchange(m_started, true) || !s.initialized || password.size() != 6)
    return false;
  mbedtls_ssl_conf_ciphersuites(&s.config, suites);
  int result = mbedtls_ssl_setup(&s.ssl, &s.config);
  if (!result)
    result = mbedtls_ssl_set_hostname(&s.ssl, "Deskflow");
  if (!result)
    result = mbedtls_ssl_set_hs_ecjpake_password(&s.ssl, bytes(password), password.size());
  if (result) {
    fail(Failure::Setup, result);
    return false;
  }
  return start();
}

bool SecureChannel::startTrusted(const QString &pemPath, const QList<QByteArray> &trustedDer)
{
  static const int suites[] = {MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, 0};
  auto &s = *m_state;
  QFile file(pemPath);
  if (m_closed || std::exchange(m_started, true) || !s.initialized || trustedDer.isEmpty() ||
      !file.open(QIODevice::ReadOnly))
    return false;
  const auto pem = file.readAll();
  if (mbedtls_x509_crt_parse(&s.local, bytes(pem), pem.size() + 1) ||
      mbedtls_pk_parse_key(&s.key, bytes(pem), pem.size() + 1, nullptr, 0, mbedtls_ctr_drbg_random, &s.rng) ||
      mbedtls_ssl_conf_own_cert(&s.config, &s.local, &s.key))
    return false;
  for (const auto &der : trustedDer) {
    if (mbedtls_x509_crt_parse_der(&s.peers, bytes(der), der.size()))
      return false;
  }
  s.pins = trustedDer;
  mbedtls_ssl_conf_ca_chain(&s.config, &s.peers, nullptr);
  mbedtls_ssl_conf_authmode(&s.config, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ciphersuites(&s.config, suites);
  // Deskflow's self-signed certificates all have CN=Deskflow. Verify the
  // entire leaf DER below in addition to mandatory TLS peer verification.
  if (mbedtls_ssl_setup(&s.ssl, &s.config) || mbedtls_ssl_set_hostname(&s.ssl, "Deskflow"))
    return false;
  return start();
}

bool SecureChannel::start()
{
  mbedtls_ssl_set_bio(&m_state->ssl, m_socket, sendBytes, receive, nullptr);
  connect(m_socket, &QTcpSocket::readyRead, this, &SecureChannel::advance);
  advance();
  return !m_closed;
}

void SecureChannel::advance()
{
  if (m_closed || m_advancing)
    return;
  QScopedValueRollback guard(m_advancing, true);
  auto *ssl = &m_state->ssl;
  if (!m_ready) {
    const int result = mbedtls_ssl_handshake(ssl);
    if (result == MBEDTLS_ERR_SSL_WANT_READ)
      return;
    if (result)
      return fail(Failure::Handshake, result);

    QByteArray der;
    if (!m_state->pins.isEmpty()) {
      const auto *cert = mbedtls_ssl_get_peer_cert(ssl);
      if (!cert || mbedtls_ssl_get_verify_result(ssl))
        return fail(Failure::Certificate);
      der = QByteArray(reinterpret_cast<const char *>(cert->raw.p), cert->raw.len);
      if (!m_state->pins.contains(der))
        return fail(Failure::Certificate);
      m_trusted = true;
    }
    m_ready = true;
    Q_EMIT ready(der);
  }
  while (!m_closed) {
    // A message slot may have just accepted a stream. Do not let the
    // control decoder consume the next record, even if already buffered.
    if (m_local)
      return pump();
    unsigned char buffer[4096];
    const int count = mbedtls_ssl_read(ssl, buffer, sizeof(buffer));
    if (count == MBEDTLS_ERR_SSL_WANT_READ)
      return;
    if (count <= 0)
      return fail(Failure::Read, count);
    m_received.append(reinterpret_cast<const char *>(buffer), count);
    if (m_received.size() > kMaxMessage)
      return fail(Failure::Frame);
    if (const auto end = m_received.indexOf('\n'); end >= 0) {
      if (end + 1 != m_received.size())
        return fail(Failure::Frame);
      const auto packet = m_received.left(end);
      m_received.clear();
      Q_EMIT message(packet);
    }
  }
}

bool SecureChannel::write(const QByteArray &message)
{
  if (!m_ready || m_closed || m_local || message.size() >= kMaxMessage || message.contains('\n'))
    return false;
  const auto packet = message + '\n';
  const int result = mbedtls_ssl_write(&m_state->ssl, bytes(packet), packet.size());
  if (result != packet.size()) {
    Q_EMIT fault(Failure::Write, result < 0 ? result : 0);
    return false;
  }
  return true;
}

bool SecureChannel::forwardLoopback(QTcpSocket *local)
{
  if (!m_ready || !m_trusted || m_closed || m_local || !m_received.isEmpty() || !local || local->thread() != thread() ||
      qobject_cast<SecureChannel *>(local->parent()) || m_socket->state() != QAbstractSocket::ConnectedState)
    return false;
  for (auto *ancestor = parent(); ancestor; ancestor = ancestor->parent()) {
    if (local == ancestor)
      return false;
  }
  const bool connecting = local->state() == QAbstractSocket::ConnectingState;
  const auto proxy = local->proxy().type();
  if (proxy != QNetworkProxy::NoProxy && (connecting || proxy != QNetworkProxy::DefaultProxy))
    return false;
  if (connecting) {
    // During connectToHost(), Qt may only expose the original numeric name.
    // pump() rechecks both actual addresses before forwarding any bytes.
    if (!QHostAddress(local->peerName()).isLoopback())
      return false;
  } else if (!connectedLoopback(*local)) {
    return false;
  }

  m_local = local;
  local->setParent(this);
  local->setReadBufferSize(kReadLimit);
  m_socket->setReadBufferSize(kReadLimit);
  m_socket->setProperty("transferring", true);
  connect(local, &QTcpSocket::connected, this, &SecureChannel::schedulePump);
  connect(local, &QTcpSocket::readyRead, this, &SecureChannel::schedulePump);
  connect(local, &QTcpSocket::bytesWritten, this, &SecureChannel::schedulePump);
  connect(m_socket, &QTcpSocket::bytesWritten, this, &SecureChannel::schedulePump);
  const auto interrupted = [this] { fail(Failure::Read); };
  connect(local, &QTcpSocket::errorOccurred, this, interrupted);
  connect(local, &QTcpSocket::disconnected, this, interrupted);
  connect(local, &QObject::destroyed, this, interrupted);
  if (connecting) {
    QTimer::singleShot(10000, this, [this] {
      if (m_local && m_local->state() == QAbstractSocket::ConnectingState)
        fail(Failure::Setup);
    });
  }
  schedulePump();
  return true;
}

void SecureChannel::schedulePump()
{
  if (m_closed || std::exchange(m_scheduled, true))
    return;
  QMetaObject::invokeMethod(
      this,
      [this] {
        m_scheduled = false;
        advance();
      },
      Qt::QueuedConnection
  );
}

void SecureChannel::pump()
{
  if (m_local->state() == QAbstractSocket::ConnectingState)
    return;
  if (!connectedLoopback(*m_local))
    return fail(Failure::Setup);

  // Queue at most one additional record past each high-water mark. Limit
  // work per event turn so sustained traffic cannot monopolize the GUI.
  auto *ssl = &m_state->ssl;
  for (int i = 0; i < 8 && !m_closed; ++i) {
    bool progress = false;
    if (m_socket->bytesToWrite() < kHighWater && (!m_pending.isEmpty() || m_local->bytesAvailable())) {
      if (m_pending.isEmpty())
        m_pending = m_local->read(kStreamChunk);
      if (m_pending.isEmpty())
        return fail(Failure::Read);
      const int n = mbedtls_ssl_write(ssl, bytes(m_pending), m_pending.size());
      if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
        return; // Retry with the very same bytes on the next socket event.
      if (n <= 0)
        return fail(Failure::Write, n);
      m_pending.remove(0, n);
      progress = true;
    }
    if (!m_closed && m_local->bytesToWrite() < kHighWater) {
      unsigned char buffer[kStreamChunk];
      const int n = mbedtls_ssl_read(ssl, buffer, sizeof(buffer));
      if (n > 0) {
        if (m_closed || m_local->write(reinterpret_cast<const char *>(buffer), n) != n)
          return fail(Failure::Write);
        progress = true;
      } else if (n != MBEDTLS_ERR_SSL_WANT_READ && n != MBEDTLS_ERR_SSL_WANT_WRITE) {
        return fail(Failure::Read, n);
      }
    }
    if (!progress)
      return;
  }
  schedulePump();
}

void SecureChannel::stopLocal()
{
  if (auto *local = m_local.data()) {
    m_local.clear();
    local->abort();
    local->deleteLater();
  }
  m_pending.clear();
}

void SecureChannel::close()
{
  if (m_closed)
    return;
  m_closed = true;
  if (m_local) {
    stopLocal();
    m_socket->abort();
  } else {
    m_socket->disconnectFromHost();
  }
}

void SecureChannel::fail(Failure failure, int code)
{
  if (m_closed)
    return;
  m_closed = true;
  stopLocal();
  // abort() may emit disconnected synchronously. Preserve the actual cause first.
  Q_EMIT fault(failure, code);
  m_socket->abort();
  Q_EMIT failed();
}

} // namespace deskflow::gui
