/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#include "FirewallCheck.h"

#include "common/Constants.h"
#include "gui/core/NetworkMonitor.h"

#include <QCoreApplication>
#include <QDir>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace deskflow::gui {
namespace {
constexpr auto kMacTool = "/usr/libexec/ApplicationFirewall/socketfilterfw";
constexpr auto kLinuxTool = "/usr/bin/firewall-cmd";

QString field(const QString &result, const QString &name)
{
  const auto prefix = name + ':';
  for (const auto &line : result.split('\n')) {
    const auto trimmed = line.trimmed();
    if (trimmed.startsWith(prefix))
      return trimmed.mid(prefix.size()).simplified();
  }
  return {};
}

bool allows(const QString &description, quint16 port, const QString &protocol)
{
  if (field(description, "protocols").split(' ').contains(protocol))
    return true;
  for (const auto &item : field(description, "ports").split(' ')) {
    if (item.section('/', 1) != protocol)
      continue;
    const auto range = item.section('/', 0, 0);
    bool firstOk, lastOk;
    const auto first = range.section('-', 0, 0).toUShort(&firstOk);
    const auto last = range.section('-', -1).toUShort(&lastOk);
    if (firstOk && lastOk && first <= port && port <= last)
      return true;
  }
  return false;
}

bool validName(const QString &name)
{
  static const QRegularExpression pattern(QStringLiteral(R"(\A[a-zA-Z0-9_.-]{1,80}\z)"));
  return pattern.match(name).hasMatch();
}
} // namespace

FirewallCheck::FirewallCheck(QObject *parent) : QObject(parent), m_status(tr("尚未检测本机防火墙。"))
{
}

void FirewallCheck::finish(const QString &status, const QString &hint)
{
  m_zone.clear();
  m_services.clear();
  m_details.clear();
  if (m_status == status && m_hint == hint)
    return;
  m_status = status;
  m_hint = hint;
  Q_EMIT changed();
}

void FirewallCheck::unknown()
{
  finish(tr("无法读取本机防火墙状态，请在系统设置中检查。"));
}

void FirewallCheck::query(const QString &program, const QStringList &args, Result done)
{
  // Never invoke a shell, sudo, --permanent, or any operation that changes a rule.
  auto *process = new QProcess(this);
  m_process = process;
  auto env = QProcessEnvironment::systemEnvironment();
  env.insert("LC_ALL", "C");
  env.insert("LANGUAGE", "C");
  process->setProcessEnvironment(env);
  process->setStandardInputFile(QProcess::nullDevice());
  process->setStandardErrorFile(QProcess::nullDevice());
  const auto complete = [this, process, done](bool ok) {
    if (process != m_process)
      return;
    m_process = nullptr;
    process->deleteLater();
    const auto data = process->readAllStandardOutput();
    if (!ok || data.size() > 65536) {
      done(false, {});
      return;
    }
    done(true, QString::fromUtf8(data).trimmed());
  };
  connect(process, &QProcess::finished, this, [complete](int code, QProcess::ExitStatus status) {
    complete(!code && status == QProcess::NormalExit);
  });
  connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart)
      complete(false);
  });
  QTimer::singleShot(3000, process, [process] {
    if (process->state() != QProcess::NotRunning)
      process->kill();
  });
  process->start(program, args, QIODevice::ReadOnly);
}

void FirewallCheck::refresh(quint16 corePort, bool visible, bool serving)
{
  m_corePort = corePort;
  m_visible = visible;
  m_serving = serving;
  if (m_process) {
    // Rapid retries reuse one in-flight check, with the latest role.
    return;
  }
#ifdef Q_OS_MACOS
  macCheck();
#elif defined(Q_OS_LINUX)
  linuxCheck();
#else
  unknown();
#endif
}

void FirewallCheck::macCheck()
{
  query(kMacTool, {"--getglobalstate"}, [this](bool ok, const QString &global) {
    if (!ok)
      return unknown();
    if (global.contains("State = 0"))
      return finish(tr("本机 macOS 应用防火墙已关闭。对方设备和路由器仍可能限制连接。"));
    if (!global.contains("State = 1") && !global.contains("State = 2"))
      return unknown();
    query(kMacTool, {"--getblockall"}, [this](bool ok, const QString &block) {
      if (!ok)
        return unknown();
      if (block.contains("set to enabled", Qt::CaseInsensitive))
        return finish(
            tr("macOS 已阻止所有传入连接。"),
            tr("本机可能无法接收配对或键鼠连接。可从本机发起配对，并检查系统的入站策略。")
        );
      if (!block.contains("set to disabled", Qt::CaseInsensitive))
        return unknown();
      query(
          kMacTool, {"--getappblocked", QCoreApplication::applicationFilePath()},
          [this](bool guiOk, const QString &gui) {
            const auto core = QDir(QCoreApplication::applicationDirPath()).filePath(kCoreBinName);
            query(kMacTool, {"--getappblocked", core}, [this, guiOk, gui](bool coreOk, const QString &output) {
              macApps(guiOk ? gui : QString(), coreOk ? output : QString());
            });
          }
      );
    });
  });
}

void FirewallCheck::macApps(const QString &gui, const QString &core)
{
  QStringList blocked;
  QStringList unknownApps;
  const auto inspect = [&](const QString &output, const QString &name) {
    if (output.contains("is blocked", Qt::CaseInsensitive) || output.contains("is denied", Qt::CaseInsensitive))
      blocked << name;
    else if (
        !output.contains("is permitted", Qt::CaseInsensitive) && !output.contains("is allowed", Qt::CaseInsensitive)
    )
      unknownApps << name;
  };
  inspect(gui, "DeskLink");
  inspect(core, "deskflow-core");
  if (!blocked.isEmpty())
    return finish(
        tr("macOS 应用防火墙已启用。"),
        tr("系统限制了 %1 的入站连接。请检查“网络 → 防火墙 → 选项”中的应用权限。").arg(blocked.join("、"))
    );
  if (!unknownApps.isEmpty())
    return finish(tr("macOS 应用防火墙已启用。无法确认 %1 的入站权限。").arg(unknownApps.join("、")));
  finish(tr("macOS 应用防火墙已启用，当前应用和核心均允许入站。"));
}

void FirewallCheck::linuxCheck()
{
  const auto interfaces = QNetworkInterface::allInterfaces();
  const QHostAddress primary(NetworkMonitor::primaryAddress(interfaces));
  if (primary.isNull())
    return finish(tr("尚无可用局域网地址，无法判断当前防火墙区域。"));
  const auto iface = std::ranges::find_if(interfaces, [&primary](const QNetworkInterface &link) {
    return std::ranges::any_of(link.addressEntries(), [&primary](const auto &a) { return a.ip() == primary; });
  });
  if (iface == interfaces.end())
    return unknown();
  query(kLinuxTool, {"--get-zone-of-interface=" + iface->name()}, [this](bool ok, const QString &zone) {
    if (!ok || !validName(zone))
      return unknown();
    query(kLinuxTool, {"--zone=" + zone, "--list-all"}, [this](bool success, const QString &settings) {
      if (!success || field(settings, "target").isEmpty())
        return unknown();
      m_zone = settings;
      m_details.clear();
      m_services = field(settings, "services").split(' ', Qt::SkipEmptyParts);
      linuxServices();
    });
  });
}

void FirewallCheck::linuxServices()
{
  // Include named services (e.g. mdns) as well as explicit port ranges.
  // Never include interface names, IP addresses or raw rules in the report.
  if (m_services.isEmpty() || m_details.size() >= 12 || field(m_zone, "target") == "ACCEPT") {
    linuxReport(m_zone, m_details);
    return;
  }
  const auto service = m_services.takeFirst();
  if (!validName(service))
    return unknown();
  query(kLinuxTool, {"--info-service=" + service}, [this](bool ok, const QString &info) {
    m_details.append(ok ? info : QString());
    linuxServices();
  });
}

void FirewallCheck::linuxReport(const QString &zone, const QStringList &services)
{
  const auto target = field(zone, "target");
  if (target.isEmpty())
    return unknown();
  const auto open = [&](quint16 port, const QString &protocol) {
    return target == "ACCEPT" || allows(zone, port, protocol) ||
           std::ranges::any_of(services, [&](const QString &detail) { return allows(detail, port, protocol); });
  };
  const bool pairing = open(24802, "tcp");
  const bool sharing = open(m_corePort, "tcp");
  const bool discovery = open(24801, "udp") || open(5353, "udp");
  const auto label = [](bool yes) { return yes ? tr("有放行规则") : tr("未见常规放行"); };
  const auto status = tr("firewalld 当前区域 · 发现 %1 · 配对 TCP 24802 %2 · 键鼠 TCP %3 "
                         "%4。仅检查常规规则，实际可达性取决于网络和其他策略。")
                          .arg(label(discovery), label(pairing))
                          .arg(m_corePort)
                          .arg(label(sharing));
  QStringList missing;
  if (!pairing && m_visible)
    missing << tr("配对");
  if (!sharing && m_serving)
    missing << tr("键鼠共享");
  QString hint;
  if (!missing.isEmpty())
    hint = tr("本机防火墙可能限制%1入站。可先在本机发起配对，双方开启「允许被发现」后可尝试自动回连。")
               .arg(missing.join("、"));
  else if (!discovery)
    hint = tr("本机防火墙可能限制设备发现。可用局域网 IP 手动连接。");
  finish(status, hint);
}

} // namespace deskflow::gui
