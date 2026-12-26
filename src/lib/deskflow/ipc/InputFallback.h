/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "common/Settings.h"
#include "common/VersionInfo.h"

namespace deskflow::core::ipc {

// This is a per-launch connection hint, never a peer identity or a trust grant.
// The host is fixed in ClientApp. No address or credential crosses this boundary.
struct InputFallback
{
  static constexpr auto environment = "DESKLINK_INPUT_FALLBACK";

  static bool allowed()
  {
    return Settings::value(Settings::Core::ProcessMode).value<Settings::ProcessMode>() == Settings::Desktop &&
           Settings::value(Settings::Security::TlsEnabled).toBool() &&
           Settings::value(Settings::Security::CheckPeers).toBool();
  }

  static QByteArray encode(quint16 port)
  {
    if (port < 1024)
      return {};
    return QByteArray("v1:") + kVersion + '+' + kVersionGitSha + ':' + QByteArray::number(port);
  }

  static quint16 decode(const QByteArray &value)
  {
    // A full round trip rejects other versions, signs, whitespace, leading
    // zeroes, extra fields, and anything outside the non-privileged port range.
    const auto port = value.mid(value.lastIndexOf(':') + 1).toUShort();
    return port >= 1024 && encode(port) == value ? port : 0;
  }
};

} // namespace deskflow::core::ipc
