/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/config/ServerConfig.h"

#include <QObject>

namespace deskflow::gui {

class ScreenLayoutModel : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QStringList directions READ directions NOTIFY changed)
  Q_PROPERTY(QString top READ top NOTIFY changed)
  Q_PROPERTY(QString bottom READ bottom NOTIFY changed)
  Q_PROPERTY(int percent READ percent NOTIFY changed)
  Q_PROPERTY(QString readOnlyReason READ readOnlyReason NOTIFY changed)

public:
  explicit ScreenLayoutModel(ServerConfig &config);

  // Order matches the four directions in ServerConfig: right, left, up, down.
  QStringList directions() const
  {
    return m_config.gridNeighbors();
  }
  QString top() const
  {
    return m_config.rightEdge().top;
  }
  QString bottom() const
  {
    return m_config.rightEdge().bottom;
  }
  int percent() const
  {
    return m_config.rightEdge().percent;
  }
  QString readOnlyReason() const;
  void refresh();

  Q_INVOKABLE bool moveScreen(int from, int to);
  Q_INVOKABLE bool setEdge(const QString &top, const QString &bottom, int percent);

Q_SIGNALS:
  void changed();
  void applied();

private:
  bool save(ServerConfig &candidate);

  ServerConfig &m_config;
};

} // namespace deskflow::gui
