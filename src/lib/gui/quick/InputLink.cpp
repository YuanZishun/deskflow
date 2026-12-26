/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "InputLink.h"
#include "DebugLog.h"
#include "SecureChannel.h"
#include "deskflow/ipc/InputFallback.h"

#include <QNetworkProxy>
#include <QTcpSocket>
#include <algorithm>

namespace deskflow::gui {

InputLink::InputLink(Pairing &pairing, DebugLog &log) : m_pairing(pairing), m_log(log)
{
  m_listener.setProxy(QNetworkProxy::NoProxy);
  connect(&m_listener, &QTcpServer::newConnection, this, &InputLink::connectClient);
  connect(&m_pairing, &Pairing::error, this, &InputLink::cancelPending);
  connect(&m_pairing, &Pairing::inputOpened, this, [this](const Pairing::Peer &peer, SecureChannel *channel) {
    if (!m_listener.isListening() || !m_pending || peer != m_target || !core::ipc::InputFallback::allowed() ||
        !channel->forwardLoopback(m_pending)) {
      cancelPending();
      channel->close();
      return;
    }
    m_pending.clear();
    attach(peer.fingerprint(), channel);
  });
}

quint16 InputLink::listen(const Pairing::Peer &peer)
{
  stop();
  if (!core::ipc::InputFallback::allowed() || peer.certificate.isEmpty() || peer != m_pairing.peer(peer.host))
    return 0;
  if (!m_listener.listen(QHostAddress::LocalHost, 0)) {
    m_log.append("core", tr("本机无法准备备用键鼠连接，将只尝试直连。"), "warning");
    return 0;
  }
  m_target = peer;
  m_log.append("core", tr("已为本次配对准备备用连接，优先直连键鼠端口。"));
  return m_listener.serverPort();
}

void InputLink::connectClient()
{
  while (auto *socket = m_listener.nextPendingConnection()) {
    if (!socket->peerAddress().isLoopback() || !m_listener.isListening() || m_pending || m_pairing.busy() ||
        m_links.value(m_target.fingerprint()) || m_target != m_pairing.peer(m_target.host) ||
        !core::ipc::InputFallback::allowed()) {
      socket->abort();
      socket->deleteLater();
      continue;
    }
    m_pending = socket;
    connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
      if (m_pending == socket)
        cancelPending();
    });
    socket->setReadBufferSize(64 * 1024);
    m_log.append("core", tr("键鼠直连未成功，正在协商已配对设备的备用通道。"));
    if (!m_pairing.request(m_target.host, {{"type", "input-v1"}}))
      cancelPending();
  }
}

void InputLink::allowClient(const Pairing::Peer &peer)
{
  // Per running sharing session. A pairing record alone never grants access.
  if (!peer.certificate.isEmpty() && peer == m_pairing.peer(peer.host) && core::ipc::InputFallback::allowed())
    m_clients.insert(peer.fingerprint());
}

bool InputLink::accept(const Pairing::Peer &peer, SecureChannel *channel, quint16 localCorePort)
{
  const auto key = peer.fingerprint();
  if (!localCorePort || !m_clients.contains(key) || m_links.value(key) || peer != m_pairing.peer(peer.host) ||
      !core::ipc::InputFallback::allowed())
    return false;

  // The remote request carries no destination. Use only our configured local
  // core port and the loopback interface, never an address supplied by a peer.
  auto *socket = new QTcpSocket(this);
  socket->setProxy(QNetworkProxy::NoProxy);
  socket->connectToHost(QHostAddress::LocalHost, localCorePort);
  if (!channel->write(R"({"type":"input-v1","accepted":true})") || !channel->forwardLoopback(socket)) {
    socket->abort();
    socket->deleteLater();
    channel->close();
    return true;
  }
  attach(key, channel);
  return true;
}

void InputLink::attach(const QByteArray &key, SecureChannel *channel)
{
  m_links.insert(key, channel);
  m_log.append("core", tr("备用传输已建立，键鼠核心仍需验证双方证书。"));
  connect(channel, &SecureChannel::failed, this, [this, key, channel] {
    if (m_links.value(key) == channel) {
      m_links.remove(key);
      m_log.append("core", tr("备用键鼠通道已断开。"), "warning");
    }
  });
}

void InputLink::cancelPending()
{
  if (!m_pending)
    return;
  auto *socket = m_pending.data();
  m_pending.clear();
  m_pairing.cancelInputRequest();
  socket->abort();
  socket->deleteLater();
}

bool InputLink::active() const
{
  return m_pending || std::any_of(m_links.cbegin(), m_links.cend(), [](const auto &link) { return !link.isNull(); });
}

void InputLink::stop()
{
  m_listener.close();
  m_target = {};
  m_clients.clear();
  closeStreams();
}

void InputLink::closeStreams()
{
  cancelPending();
  const auto links = std::exchange(m_links, {});
  for (const auto &channel : links) {
    if (channel)
      channel->close();
  }
}

} // namespace deskflow::gui
