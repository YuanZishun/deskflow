/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <QPointer>
#include <memory>

class QTcpSocket;

namespace deskflow::gui {

// Pairing authenticates a temporary password. All later requests require
// both pinned X.509 identities, including the optional loopback data stream.
class SecureChannel final : public QObject
{
  Q_OBJECT

public:
  enum class Failure
  {
    Setup,
    Handshake,
    Certificate,
    Read,
    Write,
    Frame
  };
  SecureChannel(QTcpSocket *socket, bool client);
  ~SecureChannel() override;

  bool startPairing(const QByteArray &password);
  bool startTrusted(const QString &pemPath, const QList<QByteArray> &trustedDer);
  bool write(const QByteArray &message);
  // One-way transition from framed control messages to opaque core TLS bytes.
  // On success the channel owns local. It never chooses or opens an endpoint.
  bool forwardLoopback(QTcpSocket *local);
  void close();

Q_SIGNALS:
  void ready(const QByteArray &peerDer);
  void message(const QByteArray &data);
  void failed();
  void fault(Failure failure, int code);

private:
  struct State;
  void advance();
  void schedulePump();
  void pump();
  void stopLocal();
  bool start();
  void fail(Failure failure, int code = 0);

  std::unique_ptr<State> m_state;
  QTcpSocket *m_socket;
  QPointer<QTcpSocket> m_local;
  QByteArray m_received;
  QByteArray m_pending;
  bool m_started = false;
  bool m_trusted = false;
  bool m_advancing = false;
  bool m_scheduled = false;
  bool m_ready = false;
  bool m_closed = false;
};

} // namespace deskflow::gui
