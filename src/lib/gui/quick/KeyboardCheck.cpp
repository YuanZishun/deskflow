/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "KeyboardCheck.h"

#include <QRegularExpression>
#include <QStringList>

#ifdef Q_OS_MACOS
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>
#endif

namespace deskflow::gui {

KeyboardCheck::KeyboardCheck(QObject *parent) : QObject(parent), m_status(tr("键鼠服务未启动。"))
{
}

void KeyboardCheck::refresh(bool running, bool server)
{
#ifdef Q_OS_MACOS
  // No permission prompts, event taps, key polling or input generation.
  update(
      running, server,
      MacAccess{
          AXIsProcessTrusted() != 0, CGPreflightListenEventAccess() != 0, CGPreflightPostEventAccess() != 0,
          IsSecureEventInputEnabled() != 0
      }
  );
#else
  update(running, server, std::nullopt);
#endif
}

void KeyboardCheck::reset()
{
  update(false, false, std::nullopt);
}

void KeyboardCheck::update(bool running, bool server, std::optional<MacAccess> access)
{
  if (running == m_running && server == m_server && access == m_access)
    return;

  // Do not discard core evidence when only a GUI permission has changed.
  if (!running || server != m_server) {
    m_capture = Capture::Unknown;
    m_layout = Layout::Unknown;
    m_keyboard = Keyboard::Unknown;
    m_defaultKeymap = false;
  }
  m_running = running;
  m_server = server;
  m_access = access;
  publish();
}

void KeyboardCheck::coreLine(const QString &line)
{
  if (!m_running || line.size() > 192)
    return;

  // CoreProcess splits the source-location line off debug messages. Match
  // only complete fixed events, never names, key values or arbitrary text.
  static const QRegularExpression prefix(
      QStringLiteral(R"(\A(?:\[[0-9T:.+Z -]{10,36}\]\s*)?(?:(?:INFO|WARN(?:ING)?|ERROR|DEBUG|CRITICAL):\s*)?)")
  );
  const auto body = QStringView(line).mid(prefix.match(line).capturedEnd()).trimmed();
  if (m_server) {
    if (body == u"macOS keyboard capture ready")
      m_capture = Capture::Ready;
    else if (body == u"macOS keyboard capture permission unavailable")
      m_capture = Capture::PermissionUnavailable;
    else if (body == u"macOS keyboard event tap unavailable")
      m_capture = Capture::TapUnavailable;
    else if (body == u"macOS keyboard using ASCII fallback layout") {
      // A change of layout alone does not prove that translation recovered.
      if (m_layout != Layout::TranslationFailed && m_layout != Layout::Missing)
        m_layout = Layout::AsciiFallback;
    } else if (body == u"macOS keyboard layout data unavailable")
      m_layout = Layout::Missing;
    else if (body == u"macOS keyboard layout translation failed")
      m_layout = Layout::TranslationFailed;
    else if (body == u"macOS keyboard layout translation recovered")
      m_layout = Layout::Recovered;
    else
      return;
  } else {
    if (body == u"ei: secondary keyboard ready")
      m_keyboard = Keyboard::Ready;
    else if (body == u"ei: secondary keyboard unavailable")
      m_keyboard = Keyboard::Unavailable;
    else if (body == u"ei: secondary keyboard paused")
      m_keyboard = Keyboard::Paused;
    else if (body == u"ei: secondary keyboard removed") {
      m_keyboard = Keyboard::Removed;
      m_defaultKeymap = false;
    } else if (body == u"ei: secondary keyboard has no XKB keymap, using default")
      m_defaultKeymap = true;
    else if (body == u"ei: secondary keyboard XKB keymap restored")
      m_defaultKeymap = false;
    else
      return;
  }
  publish();
}

void KeyboardCheck::publish()
{
  QStringList status;
  QStringList hints;
  if (!m_running) {
    status << tr("键鼠服务未启动。");
  } else if (m_server) {
    switch (m_capture) {
    case Capture::Unknown:
      status << tr("暂未收到核心的键盘监听状态。");
      break;
    case Capture::Ready:
      status << tr("核心已建立键盘监听。");
      break;
    case Capture::PermissionUnavailable:
      status << tr("核心未获得键盘监听权限。");
      hints << tr("请检查提供键鼠的 Mac 上的辅助功能与输入监控权限，授权后重新启动共享。");
      break;
    case Capture::TapUnavailable:
      status << tr("核心未能建立键盘事件监听。");
      hints << tr("键盘监听不可用。请检查输入监控权限并重新启动共享。");
      break;
    }

    switch (m_layout) {
    case Layout::Unknown:
      break;
    case Layout::AsciiFallback:
      status << tr("核心已采用 ASCII 兼容键盘布局。");
      break;
    case Layout::Missing:
      status << tr("核心无法读取当前键盘布局。");
      hints << tr("键盘布局数据不可用。请在提供键鼠的 Mac 上切换到 ABC 输入源后重试。");
      break;
    case Layout::TranslationFailed:
      status << tr("核心报告按键转换失败。");
      hints << tr("部分按键可能无法传递。请切换键盘布局或输入源后重试。");
      break;
    case Layout::Recovered:
      status << tr("核心已恢复按键转换。");
      break;
    }
    if (m_access && m_access->secureInput)
      hints << tr("macOS 正在使用安全输入，键盘监听可能受限。请离开密码输入框后重新检测。");
  } else {
    switch (m_keyboard) {
    case Keyboard::Unknown:
      status << tr("暂未收到核心的键盘接收状态。");
      break;
    case Keyboard::Ready:
      status << tr("Wayland 已提供虚拟键盘。");
      break;
    case Keyboard::Unavailable:
      status << tr("Wayland 虚拟键盘不可用。");
      hints << tr("鼠标可用时键盘仍可能不可用。请检查远程桌面的键盘授权后重新连接。");
      break;
    case Keyboard::Paused:
      status << tr("Wayland 虚拟键盘已暂停。");
      hints << tr("键盘输入已暂停。请确认桌面会话未锁定，若未恢复请重新连接。");
      break;
    case Keyboard::Removed:
      status << tr("Wayland 已移除虚拟键盘。");
      hints << tr("键盘设备已移除。请检查远程桌面授权并重新连接。");
      break;
    }
    if (m_defaultKeymap) {
      status << tr("核心正在使用默认键位映射。");
      hints << tr("Wayland 未提供 XKB 键位映射，部分按键可能与当前布局不符。");
    }
  }

  if (m_access && m_running && m_capture == Capture::Unknown && m_keyboard == Keyboard::Unknown) {
    if (!m_access->accessibility || !(m_server ? m_access->listen : m_access->post)) {
      status
          << (m_server ? tr("界面进程未确认辅助功能或监听权限，核心权限需单独核实。")
                       : tr("界面进程未确认辅助功能或发送权限，核心权限需单独核实。"));
    }
  }

  const auto description = status.join(' ');
  const auto advice = hints.join(' ');
  if (description == m_status && advice == m_hint)
    return;
  m_status = description;
  m_hint = advice;
  Q_EMIT changed();
}

} // namespace deskflow::gui
