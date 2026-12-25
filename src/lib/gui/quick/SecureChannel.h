/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <memory>

class QTcpSocket;

namespace deskflow::gui {

// A short-lived, bounded TLS channel. The pairing handshake authenticates a
// temporary password. All later requests require both pinned X.509 identities.
class SecureChannel final : public QObject
{
  Q_OBJECT

public:
  SecureChannel(QTcpSocket *socket, bool client);
  ~SecureChannel() override;

  bool startPairing(const QByteArray &password);
  bool startTrusted(const QString &pemPath, const QList<QByteArray> &trustedDer);
  bool write(const QByteArray &message);
  void close();

Q_SIGNALS:
  void ready(const QByteArray &peerDer);
  void message(const QByteArray &data);
  void failed();

private:
  struct State;
  void advance();
  bool start();
  void fail();

  std::unique_ptr<State> m_state;
  QTcpSocket *m_socket;
  QByteArray m_received;
  bool m_ready = false;
  bool m_closed = false;
};

} // namespace deskflow::gui
