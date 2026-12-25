/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QTimer>
#include <QVariantMap>

class ServerConfig;
class QMimeData;

namespace deskflow::gui {
class Transfers;

class ClipboardPolicy : public QObject
{
  Q_OBJECT
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
  Q_PROPERTY(bool paused READ paused NOTIFY changed)
  Q_PROPERTY(QStringList computers READ computers NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(bool sourceSupported READ sourceSupported CONSTANT)

public:
  explicit ClipboardPolicy(ServerConfig &config);
  bool enabled() const;
  void setEnabled(bool enabled);
  bool paused() const;
  bool sourceSupported() const;
  bool sendCurrent(
      const QString &name, const QString &format, const QString &host, Transfers &transfers,
      const QMimeData *provided = nullptr
  );
  QStringList computers() const;
  QString error() const
  {
    return m_error;
  }
  void refresh();

  Q_INVOKABLE void pause(bool paused);
  Q_INVOKABLE QVariantMap rule(const QString &name) const;
  Q_INVOKABLE bool save(const QString &name, const QVariantMap &rule);

Q_SIGNALS:
  void changed();
  void applied();

private:
  bool write(const QString &key, const QVariant &value);
  bool fail(const QString &message);
  const ServerConfig &m_config;
  QTimer m_timer;
  QString m_error;
};

} // namespace deskflow::gui
