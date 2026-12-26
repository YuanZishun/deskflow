/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "DebugLog.h"

#include "common/VersionInfo.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTime>

namespace deskflow::gui {
namespace {

QString summary(const QString &message)
{
  // Defense in depth for structured summaries. Drop the entire field on a
  // match, since truncating a secret or retaining the next line may leak it.
  if (message.size() > 240)
    return QObject::tr("日志过长，已省略。");
  static const QRegularExpression controls(R"([\p{C}\p{Zl}\p{Zp}])");
  auto text = message;
  text = text.replace(controls, " ").simplified();
  static const QRegularExpression sensitive(
      R"(\p{Nd}(?:[ ._-]*\p{Nd}){5}|(?:[0-9a-f]{2}[:-]){5}|[a-z0-9_+=-]{32,}|)"
      R"((?:\d{1,3}\.){3}\d{1,3}|::|(?:[0-9a-f]{1,4}:){2}|@|\\|(?:^|[ ~:='"])/|/[^/ ]+/|)"
      R"(token|password|passphrase|bearer|credential|secret|authorization|private[ _-]*key|-----BEGIN|)"
      R"(fingerprint|clipboard|key[ _-]?(?:down|up|repeat|press|stroke)|payload|\b(?:text|input|pin)\s*[:=]|)"
      R"(密码|密钥|私钥|令牌|输入内容|(?:剪贴板|按键|指纹|设备码|文件名)\s*[:=])",
      QRegularExpression::CaseInsensitiveOption
  );
  if (sensitive.match(text.normalized(QString::NormalizationForm_KC)).hasMatch())
    return QObject::tr("已隐藏敏感信息。");
  return text;
}

struct CoreEvent
{
  const char *prefix;
  const char *message;
  const char *level;
};

// Keep only fixed descriptions. A log line may contain an arbitrary peer name,
// key event, certificate, filesystem path, clipboard content or restore token.
constexpr CoreEvent events[] = {
    {"ei: secondary keyboard ready", "Wayland 键盘已就绪。", "info"},
    {"ei: secondary keyboard unavailable", "Wayland 暂无可用键盘。", "warning"},
    {"ei: secondary keyboard paused", "Wayland 键盘已暂停。", "warning"},
    {"ei: secondary keyboard removed", "Wayland 键盘设备已移除。", "warning"},
    {"ei: secondary keyboard has no XKB keymap", "Wayland 未提供键盘映射，使用默认布局。", "warning"},
    {"ei: secondary keyboard XKB keymap restored", "Wayland 键盘映射已恢复。", "info"},
    {"macOS keyboard capture ready", "Mac 核心已建立键盘事件监听。", "info"},
    {"macOS keyboard capture permission unavailable", "Mac 核心未检测到输入监听权限。", "warning"},
    {"macOS keyboard event tap unavailable", "Mac 键盘监听不可用。", "error"},
    {"macOS keyboard using ASCII fallback layout", "输入法未提供字符布局，已使用备用布局。", "info"},
    {"macOS keyboard layout data unavailable", "Mac 无可用键盘布局。", "warning"},
    {"macOS keyboard layout translation failed", "Mac 按键转换失败。", "warning"},
    {"macOS keyboard layout translation recovered", "Mac 按键转换已恢复。", "info"},
    {"cannot listen for clients", "监听失败，请检查地址和端口占用。", "error"},
    {"could not resolve address", "无法解析主机名。", "warning"},
    {"failed to connect secure socket", "TLS 连接失败。", "error"},
    {"failed to accept secure socket", "无法接受 TLS 连接。", "error"},
    {"failed to verify server certificate", "服务端证书验证失败。", "error"},
    {"fingerprint does not match trusted", "设备身份与已信任记录不符。", "warning"},
    {"failed to open trusted fingerprints", "无法读取设备信任库。", "error"},
    {"could not load client certificates", "无法加载客户端证书。", "error"},
    {"tls error occurred", "TLS 通信异常。", "error"},
    {"secure socket error", "安全连接异常。", "error"},
    {"openssl error", "OpenSSL 报错。", "error"},
    {"connected to secure socket", "已建立 TLS 连接。", "info"},
    {"accepted secure socket", "已接受 TLS 连接。", "info"},
    {"tls connection closed", "TLS 连接已关闭。", "info"},
    {"failed to connect to eis", "无法连接 Wayland 输入服务。", "error"},
    {"failed to connect to server", "无法连接键鼠服务端。", "warning"},
    {"error reading socket", "网络读取失败。", "error"},
    {"error writing socket", "网络写入失败。", "error"},
    {"failed to initialize input capture", "无法初始化 Wayland 输入捕获。", "error"},
    {"failed to start input capture", "Wayland 输入捕获启动失败，请检查授权。", "error"},
    {"portal input capture session was closed", "Wayland 输入捕获会话已关闭。", "warning"},
    {"failed to initialize remote desktop", "无法初始化 Wayland 远程桌面。", "error"},
    {"failed to start portal remote desktop", "Wayland 远程桌面启动失败，请检查授权。", "error"},
    {"portal remote desktop session was closed", "Wayland 远程桌面会话已关闭，正在重连。", "warning"},
    {"failed to create quartz event tap", "无法创建 macOS 输入监听，请检查授权。", "error"},
    {"quartz event tap was disabled by timeout", "macOS 输入监听超时，正在恢复。", "warning"},
    {"cannot open HID event driver", "无法打开 HID 驱动。", "warning"},
    {"HID post failed", "HID 输入失败，尝试 Core Graphics。", "warning"},
    {"failed to register hotkey", "无法注册快捷键。", "warning"},
    {"server protocol version not", "协议版本不兼容。", "error"},
    {"unrecognised client name", "对方设备尚未登记。", "warning"},
    {"cannot read configuration", "无法读取屏幕配置。", "error"},
    {"cannot open configuration", "无法打开屏幕配置。", "error"},
    {"failed to start server", "键鼠服务端启动失败。", "error"},
    {"failed to start client", "键鼠客户端启动失败。", "error"},
    {"detected wayland platform", "已选择 Wayland 输入后端。", "info"},
    {"detected X11 platform", "已选择 X11 输入后端。", "info"},
    {"started server, waiting for clients", "键鼠服务端正在等待连接。", "info"},
    {"started client", "键鼠客户端已启动。", "info"},
    {"accepted client connection", "收到客户端连接。", "info"},
    {"connected to server", "已连接键鼠服务端。", "info"},
    {"disconnected from server", "已断开键鼠服务端。", "warning"},
    {"stopped server", "键鼠服务端已停止。", "info"},
    {"stopped client", "键鼠客户端已停止。", "info"},
    {"core stopped with error code", "核心进程异常退出。", "error"},
};

} // namespace

DebugLog::DebugLog(QObject *parent) : QObject(parent)
{
  m_update.setSingleShot(true);
  m_update.setInterval(100);
  connect(&m_update, &QTimer::timeout, this, &DebugLog::changed);
}

void DebugLog::append(const QString &category, const QString &message, const QString &level)
{
  static const QStringList categories{"system", "discovery", "pairing", "core", "ipc", "transfer"};
  if (!categories.contains(category) || (level != "info" && level != "warning" && level != "error"))
    return;

  const auto safe = summary(message);
  if (safe.isEmpty())
    return;
  if (!m_interval.isValid() || m_interval.hasExpired(1000)) {
    m_interval.start();
    m_recent.clear();
  }
  const auto key = category + ' ' + level + ' ' + safe;
  if (m_recent.contains(key))
    return;
  if (m_recent.size() >= capacity())
    m_recent.clear();
  m_recent.insert(key);

  if (m_entries.size() >= capacity())
    m_entries.removeFirst();
  m_entries.append(
      QVariantMap{
          {"time", QTime::currentTime().toString("HH:mm:ss.zzz")},
          {"category", category},
          {"level", level},
          {"message", safe}
      }
  );
  if (!m_update.isActive())
    m_update.start();
}

void DebugLog::coreLine(const QString &line)
{
  static const QRegularExpression prefix(
      R"(\A(?:\[[0-9T:.+Z -]{10,36}\]\s*)?(?:(FATAL|CRITICAL|ERROR|WARNING|WARN|INFO|DEBUG|VERBOSE):\s*)?)",
      QRegularExpression::CaseInsensitiveOption
  );
  const auto input = line.left(512).trimmed();
  const auto match = prefix.match(input);
  const auto level = match.captured(1).toUpper();
  if (level == "VERBOSE")
    return;
  const auto body = QStringView(input).mid(match.capturedEnd());
  const bool error = level == "ERROR" || level == "FATAL" || level == "CRITICAL";
  const bool warning = level == "WARN" || level == "WARNING";
  for (const auto &event : events) {
    const auto phrase = QLatin1StringView(event.prefix);
    if (!body.startsWith(phrase, Qt::CaseInsensitive) ||
        (body.size() > phrase.size() && body.at(phrase.size()).isLetterOrNumber()))
      continue;
    auto text = QString::fromUtf8(event.message);
    // Retain only explicitly labelled, short decimal system error numbers.
    static const QRegularExpression number(
        R"(\b(?:errno|error(?: code)?|socket error|osstatus)[ :=]+(-?[0-9]{1,5})(?=$|[,;) ]))",
        QRegularExpression::CaseInsensitiveOption
    );
    if (line.size() <= 512) {
      const auto code = number.match(input);
      if (code.hasMatch())
        text += tr(" 错误码 %1").arg(code.captured(1).toInt());
    }
    QString severity = QString::fromLatin1(event.level);
    if (error)
      severity = "error";
    else if (warning && severity == "info")
      severity = "warning";
    append("core", text, severity);
    return;
  }
  if (error || warning)
    append("core", tr("核心报告了未分类的异常，原文已隐藏。"), error ? "error" : "warning");
}

void DebugLog::clear()
{
  m_update.stop();
  m_recent.clear();
  m_entries.clear();
  Q_EMIT changed();
}

QString DebugLog::report(const QString &category, bool problemsOnly) const
{
  QStringList lines;
  for (const auto &value : m_entries) {
    const auto entry = value.toMap();
    const auto group = entry.value("category").toString();
    const auto level = entry.value("level").toString();
    if ((!category.isEmpty() && category != group) || (problemsOnly && level == "info"))
      continue;
    lines.append(QStringLiteral("[%1] %2 %3  %4")
                     .arg(entry.value("time").toString(), level, group, entry.value("message").toString()));
  }
  if (lines.isEmpty())
    return {};
  const auto platform = QSysInfo::kernelType() + " " + QSysInfo::currentCpuArchitecture();
  const auto version = QString::fromLatin1(kDisplayVersion).section(' ', 0, 0);
  lines.prepend(QStringLiteral("DeskLink %1 | %2 | Qt %3").arg(version, platform, QString::fromLatin1(qVersion())));
  return lines.join('\n');
}

bool DebugLog::copy(const QString &category, bool problemsOnly)
{
  const auto text = report(category, problemsOnly);
  if (text.isEmpty() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
    return false;
  auto *clipboard = QGuiApplication::clipboard();
  if (!clipboard)
    return false;
  clipboard->setText(text);
  return true;
}

} // namespace deskflow::gui
