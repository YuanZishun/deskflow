/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <QString>
#include <optional>

namespace deskflow::gui {

// Passive diagnostics only. A GUI permission check, a core input device and
// a successfully delivered key are distinct observations.
class KeyboardCheck final : public QObject
{
  Q_OBJECT

public:
  explicit KeyboardCheck(QObject *parent = nullptr);
  QString status() const
  {
    return m_status;
  }
  QString hint() const
  {
    return m_hint;
  }
  void refresh(bool running, bool server);
  void coreLine(const QString &line);
  void reset();

Q_SIGNALS:
  void changed();

private:
  friend class KeyboardCheckTests;
  struct MacAccess
  {
    bool accessibility;
    bool listen;
    bool post;
    bool secureInput;
    bool operator==(const MacAccess &) const = default;
  };

  enum class Capture
  {
    Unknown,
    Ready,
    PermissionUnavailable,
    TapUnavailable
  };
  enum class Layout
  {
    Unknown,
    AsciiFallback,
    Missing,
    TranslationFailed,
    Recovered
  };
  enum class Keyboard
  {
    Unknown,
    Ready,
    Unavailable,
    Paused,
    Removed
  };

  void update(bool running, bool server, std::optional<MacAccess> access);
  void publish();

  bool m_running = false;
  bool m_server = false;
  std::optional<MacAccess> m_access;
  Capture m_capture = Capture::Unknown;
  Layout m_layout = Layout::Unknown;
  Keyboard m_keyboard = Keyboard::Unknown;
  bool m_defaultKeymap = false;
  QString m_status;
  QString m_hint;
};

} // namespace deskflow::gui
