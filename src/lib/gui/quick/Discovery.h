/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDeadlineTimer>
#include <QNetworkInterface>
#include <QTimer>
#include <QUdpSocket>
#include <QVariantList>
#include <memory>

namespace deskflow::gui {
class LocalServices;

// Discovery only provides untrusted endpoints. Pairing must authenticate the peer
// independently, even when a name or address matches a previously known computer.
class Discovery : public QObject
{
  Q_OBJECT

public:
  explicit Discovery(QObject *parent = nullptr);
  ~Discovery() override;

  // Pass port zero to search without publishing this computer.
  bool start(const QString &localName, quint16 pairingPort);
  void stop();
  void rescan();
  [[nodiscard]] QVariantList nearby() const;

Q_SIGNALS:
  void changed();
  void error(const QString &message);

private:
  friend class DiscoveryTests;

  struct Peer
  {
    QByteArray id;
    QString name;
    QHostAddress host;
    quint16 port;
    QDeadlineTimer expires;
    uint serviceIndex = 0;
  };

  bool startOnPort(const QString &localName, quint16 pairingPort, quint16 udpPort);
  bool open(const QString &name, quint16 pairingPort, const QList<QNetworkInterface> &interfaces, quint16 udpPort);
  void publish();
  void announceTo(const QHostAddress &address);
  void send(const QByteArray &payload);
  void readPending();
  bool receive(const QNetworkDatagram &packet);
  bool
  remember(const QByteArray &id, const QString &name, const QHostAddress &host, quint16 port, uint serviceIndex = 0);
  void serviceFound(const QByteArray &id, const QString &name, const QHostAddress &host, quint16 port, uint index);
  void serviceRemoved(const QByteArray &id, uint index);
  void expire();

  std::unique_ptr<LocalServices> m_services;
  QDeadlineTimer m_refresh;
  QUdpSocket m_socket;
  QTimer m_heartbeat;
  QTimer m_resumeRead;
  QDeadlineTimer m_nextProbe;
  QDeadlineTimer m_nextAnnouncement;
  QByteArray m_id;
  QByteArray m_announcement;
  QList<QNetworkInterface> m_lan;
  QList<QNetworkInterface> m_interfaces;
  QList<Peer> m_peers;
};

} // namespace deskflow::gui
