/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#pragma once

#include "Pairing.h"

namespace deskflow::gui {
class DebugLog;

// A desktop client tries the actual peer first. Only a failed direct connection
// reaches this loopback listener. The inner core protocol still uses its own TLS.
class InputLink final : public QObject
{
public:
  InputLink(Pairing &pairing, DebugLog &log);
  quint16 listen(const Pairing::Peer &peer);
  void allowClient(const Pairing::Peer &peer);
  bool accept(const Pairing::Peer &peer, SecureChannel *channel, quint16 localCorePort);
  void closeStreams();
  void stop();
  bool active() const;

private:
  void connectClient();
  void cancelPending();
  void attach(const QByteArray &key, SecureChannel *channel);

  Pairing &m_pairing;
  DebugLog &m_log;
  QTcpServer m_listener;
  Pairing::Peer m_target;
  QPointer<QTcpSocket> m_pending;
  QSet<QByteArray> m_clients;
  QHash<QByteArray, QPointer<SecureChannel>> m_links;
};

} // namespace deskflow::gui
