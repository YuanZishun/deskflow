/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace deskflow::clipboard {

// Only the OS-reported owner of the clipboard is usable. Never infer it from
// the foreground app or a sender-supplied flavor such as org.nspasteboard.source.
struct Source
{
#ifdef Q_OS_WIN
  static constexpr bool supported = true;
  DWORD sequence = 0;
  HWND window = nullptr;
  QString executable;

  static Source capture()
  {
    const DWORD sequence = GetClipboardSequenceNumber();
    const auto window = GetClipboardOwner();
    DWORD pid = 0;
    if (!sequence || !window || !GetWindowThreadProcessId(window, &pid) || !pid)
      return {};
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
      return {};
    wchar_t path[32768];
    DWORD length = 32768;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!ok || !length)
      return {};
    return {sequence, window, QString::fromWCharArray(path, length).section('\\', -1)};
  }

  QString owner() const
  {
    // A delayed render or another copy during the read invalidates attribution.
    if (!sequence || sequence != GetClipboardSequenceNumber() || window != GetClipboardOwner())
      return {};
    return executable;
  }
#else
  static constexpr bool supported = false;
  static Source capture()
  {
    return {};
  }
  QString owner() const
  {
    return {};
  }
#endif
};

} // namespace deskflow::clipboard
