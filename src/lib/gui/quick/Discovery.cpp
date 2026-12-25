/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "Discovery.h"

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

bool validName(const QString &name)
{
  static const QRegularExpression pattern(QStringLiteral(R"(\A[A-Za-z0-9_.-]{1,255}\z)"));
  return pattern.match(name).hasMatch();
}

bool onLink(const QNetworkDatagram &packet, const QList<QNetworkInterface> &interfaces)
{
  const auto source = packet.senderAddress();
  if (source.protocol() != QAbstractSocket::IPv4Protocol || source.isMulticast() || source == QHostAddress::AnyIPv4 ||
      source == QHostAddress::Broadcast)
    return false;

  for (const auto &iface : interfaces) {
    if (packet.interfaceIndex() && packet.interfaceIndex() != static_cast<uint>(iface.index()))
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
  QList<QNetworkInterface> interfaces;
  const auto candidates = QNetworkInterface::allInterfaces();
  for (const auto &iface : candidates) {
    const auto flags = iface.flags();
    if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
        !flags.testFlag(QNetworkInterface::CanMulticast) || flags.testFlag(QNetworkInterface::IsLoopBack) ||
        flags.testFlag(QNetworkInterface::IsPointToPoint) || iface.type() == QNetworkInterface::Virtual ||
        NetworkMonitor::isVirtualInterface(iface.humanReadableName()) ||
        NetworkMonitor::isVirtualInterface(iface.name()))
      continue;
    if (std::ranges::any_of(iface.addressEntries(), [](const auto &entry) {
          return entry.ip().protocol() == QAbstractSocket::IPv4Protocol && entry.prefixLength() > 0;
        }))
      interfaces.append(iface);
  }
  return open(localName, pairingPort, interfaces, kPort);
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
  if (pairingPort)
    m_announcement = "peer " + QByteArray::number(pairingPort) + ' ' + name.toLatin1();
  m_heartbeat.start(kHeartbeatMs);
  rescan();
  publish();
  return true;
}

void Discovery::stop()
{
  if (!m_announcement.isEmpty())
    send("gone");
  m_heartbeat.stop();
  m_resumeRead.stop();
  m_socket.close();
  m_interfaces.clear();
  m_announcement.clear();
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
    send("probe");
  }
}

void Discovery::publish()
{
  if (!m_announcement.isEmpty() && m_nextAnnouncement.hasExpired()) {
    m_nextAnnouncement = QDeadlineTimer(1000);
    send(m_announcement);
  }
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
      (!packet.destinationAddress().isNull() && packet.destinationAddress() != kGroup) || !onLink(packet, m_interfaces))
    return false;

  const auto parts = data.split(' ');
  static const QRegularExpression idPattern(QStringLiteral(R"(\A[a-f0-9]{32}\z)"));
  if (parts.size() < 3 || parts[1] == m_id || !idPattern.match(QString::fromLatin1(parts[1])).hasMatch())
    return false;
  if (parts.size() == 3 && parts[2] == "probe") {
    publish();
    return false;
  }

  const auto host = packet.senderAddress();
  auto peer = std::ranges::find(m_peers, parts[1], &Peer::id);
  if (peer != m_peers.end() && peer->host != host)
    return false;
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

  const QDeadlineTimer expires(3 * kHeartbeatMs);
  if (peer != m_peers.end()) {
    if (peer->name == name && peer->port == port)
      peer->expires = expires;
    return false;
  }
  if (m_peers.size() >= kMaxPeers)
    return false;
  m_peers.append(Peer{parts[1], name, host, port, expires});
  return true;
}

void Discovery::expire()
{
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
