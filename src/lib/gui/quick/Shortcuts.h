/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <QVariantList>

class ServerConfig;

namespace deskflow::gui {

class Shortcuts : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
  Q_PROPERTY(QStringList devices READ devices NOTIFY changed)
  Q_PROPERTY(QStringList bases READ bases CONSTANT)
  Q_PROPERTY(QString readOnlyReason READ readOnlyReason NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
  explicit Shortcuts(ServerConfig &config);
  void refresh();
  QVariantList rows() const;
  QStringList devices() const;
  QStringList bases() const;
  QString readOnlyReason() const;
  QString error() const
  {
    return m_error;
  }

  Q_INVOKABLE QString capture(int key, int modifiers) const;
  Q_INVOKABLE bool saveShortcut(int index, const QString &combo, const QString &action, const QString &target);
  Q_INVOKABLE bool removeShortcut(int index);
  Q_INVOKABLE QStringList mapping(const QString &target) const;
  Q_INVOKABLE bool setMapping(const QString &target, const QStringList &keys);

Q_SIGNALS:
  void changed();
  void errorChanged();
  void applied();

private:
  bool fail(const QString &error);
  bool save(const ServerConfig &candidate);
  ServerConfig &m_config;
  QString m_error;
};

} // namespace deskflow::gui
