/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>

class ServerConfig;

namespace deskflow::gui {

class Workspaces : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QString currentName READ currentName NOTIFY changed)
  Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
  Q_PROPERTY(QString readOnlyReason READ readOnlyReason NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)
  Q_PROPERTY(bool automatic READ automatic NOTIFY changed)
  Q_PROPERTY(bool environmentAvailable READ environmentAvailable NOTIFY changed)
  Q_PROPERTY(bool reliable READ reliable NOTIFY changed)
  Q_PROPERTY(QString matchedName READ matchedName NOTIFY changed)

public:
  explicit Workspaces(ServerConfig &config);
  QString currentName() const
  {
    return m_current;
  }
  QString error() const
  {
    return m_error;
  }
  QString readOnlyReason() const;
  QVariantList entries() const;
  void setRunning(bool running);
  void refresh();
  void monitorScreens();
  void updateScreens(QStringList ids, bool reliable = true);
  bool automatic() const
  {
    return m_automatic;
  }
  bool environmentAvailable() const
  {
    return !m_environment.isEmpty();
  }
  bool reliable() const
  {
    return m_reliable;
  }
  QString matchedName() const
  {
    return m_bindings.value(m_environment).toString();
  }
  Q_INVOKABLE bool setAutomatic(bool automatic);
  Q_INVOKABLE bool bindEnvironment(bool bind);

  Q_INVOKABLE bool create(const QString &name);
  Q_INVOKABLE bool activate(const QString &name);
  Q_INVOKABLE bool rename(const QString &name, const QString &newName);
  Q_INVOKABLE bool remove(const QString &name);

Q_SIGNALS:
  void changed();
  void errorChanged();
  void applied();

private:
  bool fail(const QString &reason);
  bool validNewName(const QString &name, const QString &except = {}) const;
  bool save(const QString &current, QVariantMap saved, bool switching);

  ServerConfig &m_config;
  QString m_current;
  QVariantMap m_saved;
  QString m_error;
  bool m_running = false;
  bool m_invalid = false;
  QTimer m_screenTimer;
  QVariantMap m_bindings;
  QString m_environment;
  bool m_automatic = false;
  bool m_reliable = false;
};

} // namespace deskflow::gui
