/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QRegularExpression>
#include <QString>

namespace deskflow::core::ipc {

// Commands are accepted exclusively from the anonymous parent process pipe.
// No generic keystroke, argument list or server configuration is transmitted.
struct ControlMessage
{
  static constexpr auto environment = "DESKFLOW_PARENT_CONTROL";
  static constexpr auto version = "stdin-v1";
  QString action;
  QString name;

  bool valid() const
  {
    static const QRegularExpression computer(R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,254}\z)");
    return (action == "focus" || action == "switch" || action == "next" || action == "back" || action == "refresh" ||
            action == "play" || action == "mute") &&
           computer.match(name).hasMatch();
  }

  QByteArray line() const
  {
    return (action + ':' + name + '\n').toLatin1();
  }
};

} // namespace deskflow::core::ipc
