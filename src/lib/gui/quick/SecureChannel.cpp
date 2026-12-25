/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "SecureChannel.h"

#include <QFile>
#include <QTcpSocket>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>

namespace deskflow::gui {
namespace {
constexpr int kMaxMessage = 12288;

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
  connect(socket, &QTcpSocket::readyRead, this, &SecureChannel::advance);
  connect(socket, &QTcpSocket::disconnected, this, &SecureChannel::fail);
}

SecureChannel::~SecureChannel() = default;

bool SecureChannel::startPairing(const QByteArray &password)
{
  static const int suites[] = {MBEDTLS_TLS_ECJPAKE_WITH_AES_128_CCM_8, 0};
  auto &s = *m_state;
  if (!s.initialized || password.size() != 6)
    return false;
  mbedtls_ssl_conf_ciphersuites(&s.config, suites);
  if (mbedtls_ssl_setup(&s.ssl, &s.config) || mbedtls_ssl_set_hostname(&s.ssl, "Deskflow") ||
      mbedtls_ssl_set_hs_ecjpake_password(&s.ssl, bytes(password), password.size()))
    return false;
  return start();
}

bool SecureChannel::startTrusted(const QString &pemPath, const QList<QByteArray> &trustedDer)
{
  static const int suites[] = {MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, 0};
  auto &s = *m_state;
  QFile file(pemPath);
  if (!s.initialized || trustedDer.isEmpty() || !file.open(QIODevice::ReadOnly))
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
  advance();
  return !m_closed;
}

void SecureChannel::advance()
{
  if (m_closed)
    return;
  auto *ssl = &m_state->ssl;
  if (!m_ready) {
    const int result = mbedtls_ssl_handshake(ssl);
    if (result == MBEDTLS_ERR_SSL_WANT_READ)
      return;
    if (result) {
      qDebug("pairing handshake error: -0x%x", -result);
      return fail();
    }

    QByteArray der;
    if (!m_state->pins.isEmpty()) {
      const auto *cert = mbedtls_ssl_get_peer_cert(ssl);
      if (!cert || mbedtls_ssl_get_verify_result(ssl))
        return fail();
      der = QByteArray(reinterpret_cast<const char *>(cert->raw.p), cert->raw.len);
      if (!m_state->pins.contains(der))
        return fail();
    }
    m_ready = true;
    Q_EMIT ready(der);
  }
  while (!m_closed) {
    unsigned char buffer[4096];
    const int count = mbedtls_ssl_read(ssl, buffer, sizeof(buffer));
    if (count == MBEDTLS_ERR_SSL_WANT_READ)
      return;
    if (count <= 0)
      return fail();
    m_received.append(reinterpret_cast<const char *>(buffer), count);
    if (m_received.size() > kMaxMessage)
      return fail();
    if (const auto end = m_received.indexOf('\n'); end >= 0) {
      if (end + 1 != m_received.size())
        return fail();
      const auto packet = m_received.left(end);
      m_received.clear();
      Q_EMIT message(packet);
    }
  }
}

bool SecureChannel::write(const QByteArray &message)
{
  if (!m_ready || m_closed || message.size() >= kMaxMessage || message.contains('\n'))
    return false;
  const auto packet = message + '\n';
  return mbedtls_ssl_write(&m_state->ssl, bytes(packet), packet.size()) == packet.size();
}

void SecureChannel::close()
{
  if (m_closed)
    return;
  m_closed = true;
  m_socket->disconnectFromHost();
}

void SecureChannel::fail()
{
  if (m_closed)
    return;
  m_closed = true;
  m_socket->abort();
  Q_EMIT failed();
}

} // namespace deskflow::gui
