/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstdint>
#include <map>
#include <utility>

namespace deskflow {

// EIS devices start paused. Only a RESUMED device may be started, and
// PAUSED/REMOVED implicitly end its sequence without requiring a stop.
// Track the device, not its capabilities: one device can serve several roles.
template <class Device> class EiEmulation
{
public:
  bool resume(Device *device)
  {
    return device && m_resumed.try_emplace(device, false).second;
  }

  bool suspend(Device *device)
  {
    return m_resumed.erase(device) != 0;
  }

  bool ready(Device *device) const
  {
    return m_resumed.contains(device);
  }

  bool active() const
  {
    for (const auto &item : m_resumed) {
      if (item.second)
        return true;
    }
    return false;
  }

  template <class Start> bool ensure(Device *device, Start start)
  {
    const auto it = m_resumed.find(device);
    if (it == m_resumed.end())
      return false;
    if (!std::exchange(it->second, true))
      start(device, ++m_sequence);
    return true;
  }

  template <class Stop> void stop(Stop stopDevice)
  {
    for (auto &[device, emulating] : m_resumed) {
      if (std::exchange(emulating, false))
        stopDevice(device);
    }
  }

  void clear()
  {
    m_resumed.clear();
  }

private:
  std::map<Device *, bool> m_resumed;
  std::uint32_t m_sequence = 0;
};

} // namespace deskflow
