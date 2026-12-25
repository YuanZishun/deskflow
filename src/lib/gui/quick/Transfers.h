/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "SecureChannel.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>
#include <QPointer>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>

namespace deskflow::gui {

// One user-confirmed transfer per instance, over a separate authenticated channel.
// An offset acknowledgement permits exactly one more bounded chunk.
class Transfers final : public QObject
{
  Q_OBJECT
  Q_PROPERTY(bool active READ active NOTIFY changed)
  Q_PROPERTY(bool pending READ pending NOTIFY changed)
  Q_PROPERTY(QString peer READ peer NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  Q_PROPERTY(bool textMode READ textMode NOTIFY changed)
  Q_PROPERTY(bool folderMode READ folderMode NOTIFY changed)
  Q_PROPERTY(quint64 offerId READ offerId NOTIFY changed)
  Q_PROPERTY(QString receivedText READ receivedText NOTIFY changed)
  Q_PROPERTY(qint64 size READ size NOTIFY changed)
  Q_PROPERTY(qint64 transferred READ transferred NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)

public:
  Transfers();
  ~Transfers() override;

  bool active() const
  {
    return m_state != State::Idle;
  }
  bool pending() const
  {
    return m_state == State::Offered;
  }
  QString peer() const
  {
    return m_peer;
  }
  QString title() const
  {
    return m_title;
  }
  bool textMode() const
  {
    return m_textMode;
  }
  bool folderMode() const
  {
    return m_folder != nullptr;
  }
  quint64 offerId() const
  {
    return m_offerId;
  }
  QString receivedText() const
  {
    return m_receivedText;
  }
  qint64 size() const
  {
    return m_size;
  }
  qint64 transferred() const
  {
    return m_offset;
  }
  QString status() const
  {
    return m_status;
  }
  QString error() const
  {
    return m_error;
  }

  Q_INVOKABLE void sendFile(const QString &host, const QUrl &file);
  Q_INVOKABLE void sendText(const QString &host, const QString &text);
  Q_INVOKABLE void accept(const QUrl &folder);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void dismiss();

  void sendClipboardFile(const QString &host, const QString &format, QByteArray bytes);
  void incoming(const QString &name, SecureChannel *channel, const QJsonObject &offer);
  void opened(quint64 requestId, SecureChannel *channel);
  void failed(quint64 requestId, const QString &error);

Q_SIGNALS:
  void openChannel(const QString &host, quint64 requestId);
  void changed();

private:
  enum class State
  {
    Idle,
    Opening,
    Offered,
    Sending,
    Receiving
  };
  void start(const QString &host);
  void attach(SecureChannel *channel);
  void handle(const QByteArray &message);
  void send(const QJsonObject &packet);
  void receiveNext();
  void finish(const QString &status, const QString &error = {});

  State m_state = State::Idle;
  QPointer<SecureChannel> m_channel;
  quint64 m_requestId = 0;
  quint64 m_offerId = 0;
  QTimer m_timeout;
  QElapsedTimer m_progress;
  QFile m_source;
  struct Folder;
  std::unique_ptr<Folder> m_folder;
  std::unique_ptr<QTemporaryFile> m_target;
  QString m_destination;
  QByteArray m_payload;
  QString m_peer, m_title, m_receivedText, m_status, m_error;
  qint64 m_size = 0;
  qint64 m_offset = 0;
  bool m_textMode = false;
};

} // namespace deskflow::gui
