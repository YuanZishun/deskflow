/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ScreenLayoutModel.h"

#include "common/Settings.h"

namespace deskflow::gui {

ScreenLayoutModel::ScreenLayoutModel(ServerConfig &config) : m_config(config)
{
}

QString ScreenLayoutModel::readOnlyReason() const
{
  if (m_config.useExternalConfig())
    return tr("正在使用外部配置文件，请在原文件中调整屏幕位置。");
  if (!Settings::isWritable())
    return tr("当前配置为只读，无法保存排列。");
  if (m_config.numComputers() > 1 && directions().isEmpty())
    return tr("当前排列包含四向编辑器无法表示的位置，请使用经典界面调整。");
  return {};
}

void ScreenLayoutModel::refresh()
{
  Q_EMIT changed();
}

bool ScreenLayoutModel::moveScreen(int from, int to)
{
  ServerConfig candidate = m_config;
  return candidate.moveNeighbor(from, to) && save(candidate);
}

bool ScreenLayoutModel::setEdge(const QString &top, const QString &bottom, int percent)
{
  ServerConfig candidate = m_config;
  return candidate.setRightEdge({top, bottom, percent}) && save(candidate);
}

bool ScreenLayoutModel::save(ServerConfig &candidate)
{
  if (!readOnlyReason().isEmpty())
    return false;

  if (candidate == m_config)
    return true;

  if (!m_config.apply(candidate))
    return false;
  refresh();
  Q_EMIT applied();
  return true;
}

} // namespace deskflow::gui
