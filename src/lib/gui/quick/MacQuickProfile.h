/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <sys/stat.h>
#include <unistd.h>

namespace deskflow::gui {

// Previous test packages stored the profile next to the bundle. Never import
// credentials from an unrelated directory when the application is moved.
inline QString macQuickProfilePath(const QString &executableDir, const QString &dataHome)
{
  const QDir package(QDir::cleanPath(executableDir + "/../../.."));
  const QFileInfo legacy(package.filePath("TestProfile"));
  if ((package.dirName() == "Deskflow-Quick" || package.dirName() == "DeskLink") && legacy.isDir() &&
      !legacy.isSymLink() && legacy.ownerId() == geteuid() &&
      !(legacy.permissions() & (QFileDevice::WriteGroup | QFileDevice::WriteOther)) &&
      QFileInfo(legacy.filePath() + "/config/Deskflow/Deskflow.conf").isFile())
    return legacy.filePath();

  return QDir(dataHome).filePath("Deskflow Quick");
}

inline bool configureMacQuickProfile(const QString &executableDir)
{
  // Match the private permissions of the original .command launcher.
  umask(0077);
  const auto home = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (home.isEmpty())
    return false;
  const QDir profile(macQuickProfilePath(executableDir, home));
  const auto configure = [&profile](const char *key, const QString &subdir) {
    if (!qEnvironmentVariableIsEmpty(key))
      return true;
    const auto path = profile.filePath(subdir);
    return QDir().mkpath(path) && QFileInfo(path).isWritable() && qputenv(key, QFile::encodeName(path));
  };
  return configure("XDG_CONFIG_HOME", "config") && configure("XDG_STATE_HOME", "state") &&
         configure("XDG_CACHE_HOME", "cache");
}

} // namespace deskflow::gui
