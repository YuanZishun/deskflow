/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "ControlMessage.h"

#include <functional>

#ifdef Q_OS_WIN
#include <QTimer>
#include <qt_windows.h>
#else
#include <QSocketNotifier>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace deskflow::core::ipc {

// Owned by the Qt main thread. Commands are posted to the Deskflow event queue
// instead of touching the server's client list from this thread.
class ParentControl : public QObject
{
public:
  using Receiver = std::function<void(const ControlMessage &)>;

  bool listen(Receiver receiver)
  {
    if (qEnvironmentVariable(ControlMessage::environment) != ControlMessage::version)
      return false;
    m_receiver = std::move(receiver);
#ifdef Q_OS_WIN
    const HANDLE pipe = GetStdHandle(STD_INPUT_HANDLE);
    if (GetFileType(pipe) != FILE_TYPE_PIPE)
      return false;
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, timer, pipe] {
      DWORD available = 0;
      if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
        timer->stop();
        return;
      }
      if (available == 0)
        return;
      char data[512];
      DWORD size = 0;
      if (!ReadFile(pipe, data, qMin<DWORD>(available, sizeof(data)), &size, nullptr) || size == 0 ||
          !consume(data, size))
        timer->stop();
    });
    timer->start(50);
#else
    struct stat status{};
    if (getuid() != geteuid() || getgid() != getegid() || fstat(STDIN_FILENO, &status) != 0 ||
        (!S_ISFIFO(status.st_mode) && !S_ISSOCK(status.st_mode)))
      return false;
    auto *reader = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(reader, &QSocketNotifier::activated, this, [this, reader] {
      char data[512];
      const auto size = read(STDIN_FILENO, data, sizeof(data));
      if (size < 0 && (errno == EAGAIN || errno == EINTR))
        return;
      if (size <= 0 || !consume(data, size))
        reader->setEnabled(false);
    });
#endif
    return true;
  }

private:
  bool consume(const char *data, qsizetype size)
  {
    m_buffer.append(data, size);
    for (;;) {
      const auto end = m_buffer.indexOf('\n');
      if (end < 0)
        return m_buffer.size() <= 264;
      const auto line = m_buffer.left(end);
      m_buffer.remove(0, end + 1);
      const auto separator = line.indexOf(':');
      if (separator <= 0 || end > 264)
        return false;
      const ControlMessage message{
          QString::fromLatin1(line.left(separator)), QString::fromLatin1(line.mid(separator + 1))
      };
      if (!message.valid())
        return false;
      m_receiver(message);
    }
  }

  Receiver m_receiver;
  QByteArray m_buffer;
};

} // namespace deskflow::core::ipc
