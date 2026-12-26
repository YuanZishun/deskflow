/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "Discovery.h"
#include "LocalServices.h"

#include "gui/core/NetworkMonitor.h"

#include <QNetworkDatagram>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>

namespace deskflow::gui {
namespace {
const QHostAddress kGroup(QStringLiteral("239.255.24.80"));
constexpr quint16 kPort = 24801;
constexpr int kHeartbeatMs = 4000;
constexpr int kMaxPeers = 64;
constexpr int kMaxBytes = 320;
constexpr int kInvitationMs = 3 * kHeartbeatMs;
constexpr int kServiceMs = 60000;

bool validToken(const QByteArray &value)
{
  return value.size() == 32 &&
         std::ranges::all_of(value, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool validName(const QString &name)
{
  static const QRegularExpression pattern(QStringLiteral(R"(\A[A-Za-z0-9_.-]{1,255}\z)"));
  return pattern.match(name).hasMatch();
}

bool onLink(const QHostAddress &source, uint index, const QList<QNetworkInterface> &interfaces)
{
  if (source.protocol() != QAbstractSocket::IPv4Protocol || source.isMulticast() || source == QHostAddress::AnyIPv4 ||
      source == QHostAddress::Broadcast)
    return false;

  for (const auto &iface : interfaces) {
    if (index && index != static_cast<uint>(iface.index()))
      continue;
    const auto addresses = iface.addressEntries();
    for (const auto &entry : addresses) {
      if (entry.prefixLength() > 0 && entry.broadcast() != source &&
          source.isInSubnet(entry.ip(), entry.prefixLength()))
        return true;
    }
  }
  return false;
}
} // namespace

Discovery::Discovery(QObject *parent) : QObject(parent)
{
  // Multicast discovery is local to each selected LAN interface.
  m_socket.setProxy(QNetworkProxy::NoProxy);
  connect(&m_heartbeat, &QTimer::timeout, this, &Discovery::expire);
  connect(&m_heartbeat, &QTimer::timeout, this, &Discovery::publish);
  m_resumeRead.setSingleShot(true);
  connect(&m_resumeRead, &QTimer::timeout, this, &Discovery::readPending);
  connect(&m_socket, &QUdpSocket::readyRead, this, &Discovery::readPending);
}

Discovery::~Discovery()
{
  blockSignals(true);
  stop();
}

bool Discovery::start(const QString &localName, quint16 pairingPort)
{
  return startOnPort(localName, pairingPort, kPort);
}

bool Discovery::startOnPort(const QString &localName, quint16 pairingPort, quint16 udpPort)
{
  QList<QNetworkInterface> interfaces;
  const auto candidates = QNetworkInterface::allInterfaces();
  for (const auto &iface : candidates) {
    if (!NetworkMonitor::isLanInterface(iface) || !iface.flags().testFlag(QNetworkInterface::CanMulticast))
      continue;
    if (std::ranges::any_of(iface.addressEntries(), [](const auto &entry) {
          return entry.ip().protocol() == QAbstractSocket::IPv4Protocol && entry.prefixLength() > 0;
        }))
      interfaces.append(iface);
  }
  const bool udp = open(localName, pairingPort, interfaces, udpPort);
  if (interfaces.isEmpty() || (pairingPort && !validName(localName)))
    return false;
  // DNS-SD can still work when the custom UDP group/port is unavailable.
  m_lan = interfaces;
  if (!udp) {
    m_id = QUuid::createUuid().toString(QUuid::Id128).toLatin1();
  }
  m_services = std::make_unique<LocalServices>(m_id, interfaces);
  connect(m_services.get(), &LocalServices::found, this, &Discovery::serviceFound);
  connect(m_services.get(), &LocalServices::removed, this, &Discovery::serviceRemoved);
  const bool dns = m_services->start(localName, pairingPort);
  if (!udp && dns)
    m_heartbeat.start(kHeartbeatMs);
  m_refresh = QDeadlineTimer(24000);
  return udp || dns;
}

bool Discovery::open(
    const QString &name, quint16 pairingPort, const QList<QNetworkInterface> &interfaces, quint16 udpPort
)
{
  stop();
  if (pairingPort && !validName(name)) {
    Q_EMIT error(tr("Invalid computer name for discovery."));
    return false;
  }
  if (!m_socket.bind(QHostAddress::AnyIPv4, udpPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
    Q_EMIT error(m_socket.errorString());
    return false;
  }
  m_socket.setSocketOption(QUdpSocket::MulticastTtlOption, 1);
  m_socket.setSocketOption(QUdpSocket::MulticastLoopbackOption, 1);
  for (const auto &iface : interfaces) {
    if (m_socket.joinMulticastGroup(kGroup, iface))
      m_interfaces.append(iface);
  }
  if (m_interfaces.isEmpty()) {
    m_socket.close();
    Q_EMIT error(tr("No IPv4 LAN interface available for discovery. Use a manual connection."));
    return false;
  }

  // A new nonce for each activation suppresses our own packets without
  // broadcasting a persistent identifier, certificate or device code.
  m_id = QUuid::createUuid().toString(QUuid::Id128).toLatin1();
  m_pairingPort = pairingPort;
  if (pairingPort)
    m_announcement = "peer " + QByteArray::number(pairingPort) + ' ' + name.toLatin1();
  m_heartbeat.start(kHeartbeatMs);
  rescan();
  publish();
  return true;
}

void Discovery::stop()
{
  m_services.reset();
  if (!m_announcement.isEmpty())
    send("gone");
  m_heartbeat.stop();
  m_resumeRead.stop();
  m_socket.close();
  m_interfaces.clear();
  m_lan.clear();
  m_announcement.clear();
  m_pairingPort = 0;
  m_consumed.clear();
  m_callbackWindow = {};
  m_callbackCount = 0;
  m_nextProbe = QDeadlineTimer();
  m_nextAnnouncement = QDeadlineTimer();
  if (!m_peers.isEmpty()) {
    m_peers.clear();
    Q_EMIT changed();
  }
}

void Discovery::rescan()
{
  if (m_heartbeat.isActive() && m_nextProbe.hasExpired()) {
    m_nextProbe = QDeadlineTimer(1000);
    if (m_socket.isValid())
      send("probe");
    if (m_services) {
      m_services->refresh();
      m_refresh = QDeadlineTimer(24000);
    }
  }
}

void Discovery::publish()
{
  if (!m_announcement.isEmpty() && m_nextAnnouncement.hasExpired()) {
    m_nextAnnouncement = QDeadlineTimer(1000);
    send(m_announcement);
    // On some WLANs announcements reach only one side. Tell the peers
    // already seen through DNS-SD about this visible instance directly.
    for (auto &peer : m_peers) {
      if (peer.serviceIndex)
        announceTo(peer);
    }
  }
}

void Discovery::announceTo(Peer &peer)
{
  if (m_announcement.isEmpty() || !m_socket.isValid() || peer.serviceExpires.hasExpired())
    return;
  // Keep the original frame unchanged so earlier versions still discover us.
  m_socket.writeDatagram("Deskflow/1 " + m_id + ' ' + m_announcement, peer.host, m_socket.localPort());
  offer(peer);
}

bool Discovery::canUseCallback(const Peer &peer, uint index) const
{
  return m_pairingPort && peer.port == m_pairingPort && !m_announcement.isEmpty() && index && m_socket.isValid() &&
         m_heartbeat.isActive() && !peer.expires.hasExpired() && onLink(peer.host, index, m_interfaces);
}

void Discovery::offer(Peer &peer)
{
  if (!canUseCallback(peer, peer.serviceIndex) || peer.serviceExpires.hasExpired())
    return;
  // Retransmit a live challenge on the heartbeat. A new challenge must have
  // actually left our socket before it can authorize a return notification.
  if (peer.issued.expires.hasExpired() || peer.issued.index != peer.serviceIndex) {
    peer.issued = {
        QUuid::createUuid().toString(QUuid::Id128).toLatin1(), QDeadlineTimer(kInvitationMs), peer.serviceIndex
    };
  }
  const auto data = "Deskflow/1 " + m_id + " offer " + peer.id + ' ' + peer.issued.challenge;
  if (m_socket.writeDatagram(data, peer.host, m_socket.localPort()) != data.size())
    peer.issued = {};
}

bool Discovery::allowCallback()
{
  // Permit pairing followed immediately by a role request, but bound both
  // the rate of return connections and the size of the replay cache.
  if (m_callbackWindow.hasExpired()) {
    m_callbackWindow = QDeadlineTimer(2000);
    m_callbackCount = 0;
  }
  if (m_callbackCount >= 6)
    return false;
  ++m_callbackCount;
  return true;
}

bool Discovery::requestCallback(const QHostAddress &host, quint16 port, const QByteArray &nonce)
{
  if (!validToken(nonce) || m_consumed.contains(nonce))
    return false;
  for (auto &peer : m_peers) {
    auto &invitation = peer.received;
    if (peer.host != host || peer.port != port || invitation.expires.hasExpired() ||
        !canUseCallback(peer, invitation.index) || m_consumed.contains(invitation.challenge))
      continue;
    if (!allowCallback())
      return false;
    const auto data = "Deskflow/1 " + m_id + " callback " + peer.id + ' ' + invitation.challenge + ' ' + nonce;
    if (m_socket.writeDatagram(data, peer.host, m_socket.localPort()) != data.size())
      return false;
    m_consumed.insert(invitation.challenge, QDeadlineTimer(kServiceMs));
    m_consumed.insert(nonce, QDeadlineTimer(kServiceMs));
    invitation = {};
    return true;
  }
  return false;
}

void Discovery::receiveInvitation(const QList<QByteArray> &parts, Peer &peer, uint index)
{
  if (parts.size() < 5 || parts[3] != m_id || !validToken(parts[4]) || !canUseCallback(peer, index))
    return;
  if (parts[2] == "offer" && parts.size() == 5) {
    if (peer.received.challenge != parts[4] && !m_consumed.contains(parts[4]))
      peer.received = {parts[4], QDeadlineTimer(kInvitationMs), index};
    return;
  }
  if (parts[2] != "callback" || parts.size() != 6 || !validToken(parts[5]) || peer.serviceIndex != index ||
      peer.serviceExpires.hasExpired() || peer.issued.index != index || peer.issued.expires.hasExpired() ||
      peer.issued.challenge != parts[4] || m_consumed.contains(parts[5]) || !allowCallback())
    return;

  // Consume before notifying listeners, including listeners that re-enter
  // discovery or stop it. Neither the port nor the host comes from the frame.
  const auto host = peer.host;
  const auto port = peer.port;
  m_consumed.insert(parts[5], QDeadlineTimer(kServiceMs));
  peer.issued = {};
  offer(peer);
  Q_EMIT callbackRequested(host, port, parts[5]);
}

void Discovery::send(const QByteArray &payload)
{
  const auto message = "Deskflow/1 " + m_id + ' ' + payload;
  for (const auto &iface : std::as_const(m_interfaces)) {
    m_socket.setMulticastInterface(iface);
    if (m_socket.multicastInterface().index() == iface.index())
      m_socket.writeDatagram(message, kGroup, m_socket.localPort());
  }
}

void Discovery::readPending()
{
  if (m_resumeRead.isActive() || !m_heartbeat.isActive())
    return;

  // Limit work per event loop turn and notify QML only once per batch.
  bool updated = false;
  for (int count = 0; count < 32 && m_socket.hasPendingDatagrams(); ++count)
    updated |= receive(m_socket.receiveDatagram(kMaxBytes + 1));
  if (m_socket.hasPendingDatagrams())
    m_resumeRead.start(100);
  if (updated)
    Q_EMIT changed();
}

bool Discovery::receive(const QNetworkDatagram &packet)
{
  const auto data = packet.data();
  if (packet.senderPort() != m_socket.localPort() || data.size() > kMaxBytes || !data.startsWith("Deskflow/1 ") ||
      !onLink(packet.senderAddress(), packet.interfaceIndex(), m_interfaces))
    return false;

  const auto parts = data.split(' ');
  if (parts.size() < 3 || parts[1] == m_id || !validToken(parts[1]))
    return false;
  const auto host = packet.senderAddress();
  auto peer = std::ranges::find(m_peers, parts[1], &Peer::id);
  if (peer != m_peers.end() && peer->host != host)
    return false;
  const auto destination = packet.destinationAddress();
  if (!destination.isNull() && destination != kGroup) {
    const auto iface = std::ranges::find_if(m_interfaces, [&](const QNetworkInterface &link) {
      if (packet.interfaceIndex() && packet.interfaceIndex() != static_cast<uint>(link.index()))
        return false;
      return std::ranges::any_of(link.addressEntries(), [&](const auto &entry) {
        return entry.ip() == destination && entry.prefixLength() > 0 &&
               host.isInSubnet(destination, entry.prefixLength());
      });
    });
    if (iface == m_interfaces.end())
      return false;
    if (parts[2] != "peer") {
      if (peer != m_peers.end() && packet.destinationPort() == m_socket.localPort())
        receiveInvitation(parts, *peer, iface->index());
      return false;
    }
  }
  if (parts.size() == 3 && parts[2] == "probe") {
    publish();
    return false;
  }

  if (parts.size() == 3 && parts[2] == "gone" && peer != m_peers.end()) {
    m_peers.erase(peer);
    return true;
  }
  if (parts.size() != 5 || parts[2] != "peer")
    return false;
  const auto port = parts[3].toUShort();
  const auto name = QString::fromLatin1(parts[4]);
  if (!port || QByteArray::number(port) != parts[3] || !validName(name))
    return false;

  return remember(parts[1], name, host, port);
}

void Discovery::serviceFound(
    const QByteArray &id, const QString &name, const QHostAddress &host, quint16 port, uint index
)
{
  if (!index || !port || id == m_id || !validToken(id) || !validName(name) || !onLink(host, index, m_lan))
    return;
  for (const auto &iface : std::as_const(m_lan)) {
    const auto entries = iface.addressEntries();
    if (std::ranges::any_of(entries, [&host](const auto &entry) { return entry.ip() == host; }))
      return;
  }
  if (remember(id, name, host, port, index))
    Q_EMIT changed();
}

void Discovery::serviceRemoved(const QByteArray &id, uint index)
{
  if (m_peers.removeIf([&](const Peer &peer) { return peer.id == id && peer.serviceIndex == index; }))
    Q_EMIT changed();
}

bool Discovery::remember(
    const QByteArray &id, const QString &name, const QHostAddress &host, quint16 port, uint serviceIndex
)
{
  // Bonjour and the legacy UDP heartbeat use one entry per activation.
  auto peer = std::ranges::find(m_peers, id, &Peer::id);
  const QDeadlineTimer expires(serviceIndex ? kServiceMs : 3 * kHeartbeatMs);
  if (peer != m_peers.end()) {
    if (peer->host == host && peer->name == name && peer->port == port) {
      if (expires > peer->expires)
        peer->expires = expires;
      if (serviceIndex) {
        const bool newlyVisible = peer->serviceIndex != serviceIndex || peer->serviceExpires.hasExpired();
        peer->serviceIndex = serviceIndex;
        peer->serviceExpires = expires;
        if (newlyVisible)
          announceTo(*peer);
      }
    }
    return false;
  }
  if (m_peers.size() >= kMaxPeers)
    return false;
  m_peers.append(Peer{id, name, host, port, expires, serviceIndex, serviceIndex ? expires : QDeadlineTimer(), {}, {}});
  if (serviceIndex)
    announceTo(m_peers.last());
  return true;
}

void Discovery::expire()
{
  m_consumed.removeIf([](QHash<QByteArray, QDeadlineTimer>::iterator it) { return it.value().hasExpired(); });
  if (m_services && m_refresh.hasExpired())
    rescan();
  if (m_peers.removeIf([](const Peer &peer) { return peer.expires.hasExpired(); }))
    Q_EMIT changed();
}

QVariantList Discovery::nearby() const
{
  QVariantList result;
  for (const auto &peer : m_peers) {
    result.append(
        QVariantMap{
            {QStringLiteral("name"), peer.name},
            {QStringLiteral("host"), peer.host.toString()},
            {QStringLiteral("port"), peer.port},
            {QStringLiteral("online"), false},
            {QStringLiteral("paired"), false}
        }
    );
  }
  return result;
}

} // namespace deskflow::gui
