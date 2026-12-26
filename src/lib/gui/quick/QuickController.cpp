/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "QuickController.h"

#include "deskflow/ipc/InputFallback.h"
#include "gui/TlsUtility.h"
#include "net/FingerprintDatabase.h"
#include "net/SecureUtils.h"

#ifdef Q_OS_MACOS
#include "gui/OSXHelpers.h"
#endif

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslCertificate>
#include <QTime>

namespace deskflow::gui {
using core::ConnectionRefusal;
using core::ConnectionState;
using core::ProcessState;

namespace {
bool authorizeNativeInput()
{
#ifdef Q_OS_MACOS
  return checkMacAssistiveDevices();
#else
  return true;
#endif
}

bool ensureCertificate()
{
  const auto path = Settings::value(Settings::Security::Certificate).toString();
  if (!QFile::exists(path)) {
    if (!TlsUtility::generateCertificate() ||
        !QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner))
      return false;
  }
  return TlsUtility::isCertValid() && TlsUtility::getCertKeyLength() >= 2048;
}

// Never truncate the previous database on a read or write failure. Preserve
// lines not understood by this version, including other fingerprint formats.
bool addPin(const QString &path, const Fingerprint &pin)
{
  if (!pin.isValid() || pin.data.size() != 32)
    return false;
  QByteArray original;
  if (QFile input(path); input.exists()) {
    if (!input.open(QIODevice::ReadOnly))
      return false;
    original = input.readAll();
    if (input.error() != QFile::NoError)
      return false;
    FingerprintDatabase db;
    QTextStream stream(original);
    db.readStream(stream);
    if (db.isTrusted(pin))
      return true;
  }
  if (!original.isEmpty() && !original.endsWith('\n'))
    original.append('\n');
  original.append(pin.toDbLine().toUtf8()).append('\n');
  QSaveFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(original) == original.size() && file.commit();
}
} // namespace

QuickController::QuickController()
    : QuickController(
          QDir(QCoreApplication::applicationDirPath()).filePath(kCoreBinName), kCoreIpcName, authorizeNativeInput
      )
{
}

QuickController::QuickController(const QString &program, const QString &endpoint, bool (*authorizeInput)())
    : m_core(m_config, program, endpoint),
      m_authorizeInput(authorizeInput)
{
  observeDiagnostics();
  m_pairing.setCallbackRequester([this](const QHostAddress &host, quint16 port, const QByteArray &nonce) {
    return m_discovery.requestCallback(host, port, nonce);
  });
  connect(&m_discovery, &Discovery::callbackRequested, &m_pairing, &Pairing::respondToCallback);
  m_core.enableDesktopControl();
  connect(&m_core, &CoreProcess::controlChannelRejected, this, [this] {
    fail(tr("本地 IPC 身份校验失败，请停止共享并检查是否有其他核心进程。"), "ipc");
  });
  connect(&m_core, &CoreProcess::controlAvailableChanged, this, &QuickController::changed);
  connect(&m_core, &CoreProcess::controlFailed, this, [this] {
    fail(tr("操作未执行，请检查目标是否在线、锁屏状态和快捷键设置。"), "ipc");
  });
  connect(&m_core, &CoreProcess::controlTargetChanged, this, [this](const QString &target) {
    if (m_controlTarget == target)
      return;
    m_controlTarget = target;
    record(tr("正在控制 %1").arg(target));
    if (indicators())
      Q_EMIT showIndicator(target, 0);
  });
  connect(&m_workspaces, &Workspaces::applied, this, &QuickController::refreshConfig);
  connect(&m_shortcuts, &Shortcuts::applied, this, &QuickController::applyConfig);
  connect(&m_clipboard, &ClipboardPolicy::applied, this, &QuickController::applyConfig);
  connect(&m_pairing, &Pairing::changed, this, &QuickController::changed);
  connect(&m_pairing, &Pairing::progress, this, [this](const QString &message) {
    if (m_pairingRequested || !m_requestedRole.isEmpty()) {
      m_pairingStatus = message;
      record(message);
    }
  });
  connect(&m_pairing, &Pairing::error, this, [this](const QString &message) {
    m_pairingError = message;
    if (std::exchange(m_pairingRequested, false))
      Q_EMIT pairingFailed(message);
    if (!std::exchange(m_requestedRole, QString()).isEmpty())
      Q_EMIT peerConnectionResult(std::exchange(m_roleHost, QString()), false, message);
    if (m_transferRequest)
      m_transfers.failed(*std::exchange(m_transferRequest, std::nullopt), message);
    fail(message, {}); // Pairing emits a separate sanitized diagnostic.
    identifyNext();
  });
  connect(&m_pairing, &Pairing::paired, this, [this](const QString &name, const QString &address) {
    m_pairingRequested = false;
    m_pairingError.clear();
    m_error.clear();
    record(tr("已与 %1 配对").arg(name));
    Q_EMIT paired(name, address);
  });
  connect(&m_pairing, &Pairing::authenticated, this, &QuickController::onRequest);
  connect(&m_pairing, &Pairing::response, this, [this](const Pairing::Peer &peer, const QJsonObject &response) {
    const auto role = std::exchange(m_requestedRole, QString());
    const auto roleHost = std::exchange(m_roleHost, QString());
    bool accepted = response.value("accepted").toBool();
    if (!accepted) {
      if (!role.isEmpty() && role == "server")
        fail(tr("对方未能切换到被控模式。如果对方正在共享键鼠，请选用对方的键鼠，或先停止共享。"), "pairing");
      else
        fail(tr("对方未能执行请求，请检查对方的权限、端口和当前连接。"), "pairing");
    } else if (!role.isEmpty()) {
      accepted = activatePeer(peer, role == "server", response.value("inputFallback").toInt() == 1);
      if (!accepted && m_error.isEmpty())
        fail(tr("本机核心未启动，请检查连接诊断。"));
    }
    if (!role.isEmpty()) {
      m_pairingError = accepted ? QString() : m_error;
      Q_EMIT peerConnectionResult(roleHost, accepted, m_pairingError);
    }
    identifyNext();
  });
  connect(&m_transfers, &Transfers::openChannel, this, [this](const QString &address, quint64 id) {
    if (pairing()) {
      m_transfers.failed(id, tr("请等待当前请求完成。"));
      return;
    }
    m_transferRequest = id;
    m_pairing.request(address, {{"type", "offer"}});
  });
  connect(&m_pairing, &Pairing::opened, this, [this](SecureChannel *channel) {
    if (m_transferRequest)
      m_transfers.opened(*std::exchange(m_transferRequest, std::nullopt), channel);
    else
      channel->close();
  });
  m_core.setMode(Settings::value(Settings::Core::CoreMode).value<Settings::CoreMode>());
  connect(&m_core, &CoreProcess::processStateChanged, this, [this](ProcessState state) {
    m_workspaces.setRunning(running());
    if (state == ProcessState::Starting || state == ProcessState::Started) {
      m_keyboard.refresh(true, server());
      if (m_initialized && state == ProcessState::Started)
        refreshFirewall();
    }
    if (state == ProcessState::Stopped) {
      m_keyboard.reset();
      if (m_initialized && !m_shutdown)
        refreshFirewall();
    }
    if (state != ProcessState::Started) {
      m_controlTarget.clear();
      m_clients.clear();
      m_pendingClient.clear();
      m_peerFingerprint.clear();
    }
    if (state == ProcessState::Stopped) {
      // Explicit stop has already revoked all grants. During a layout
      // restart, close transports but retain grants for this session.
      if (m_stopping)
        m_inputLink.closeStreams();
      else
        m_inputLink.stop();
      if (!m_stopping && m_error.isEmpty())
        fail(tr("核心进程意外退出，请检查权限和连接配置。"), "core");
      m_stopping = false;
    }
    record(status());
  });
  connect(&m_core, &CoreProcess::connectionStateChanged, this, [this](ConnectionState state) {
    if (state == ConnectionState::Connected || state == ConnectionState::Listening)
      m_error.clear();
    record(status());
  });
  connect(&m_core, &CoreProcess::connectedClientsChanged, this, [this](const QStringList &clients) {
    if (running() && server()) {
      m_clients = clients;
      Q_EMIT changed();
    }
  });
  connect(&m_core, &CoreProcess::error, this, [this](CoreProcess::Error error) {
    fail(
        error == CoreProcess::Error::AddressMissing ? tr("请填写目标地址。")
                                                    : tr("无法启动核心，请检查同目录的 deskflow-core 和配置文件权限。")
    );
  });
  connect(&m_core, &CoreProcess::daemonIpcClientConnectionFailed, this, [this] {
    fail(tr("无法连接系统服务，请检查 Deskflow 服务是否已启动。"), "ipc");
  });
  connect(&m_core, &CoreProcess::connectionRefused, this, [this](ConnectionRefusal reason) {
    switch (reason) {
    case ConnectionRefusal::AlreadyConnected:
      fail(tr("设备名称重复，请修改本机名称后重试。"), "core");
      break;
    case ConnectionRefusal::UnknownClient:
      fail(tr("主机尚未登记本机，请将本机加入屏幕排列。"), "core");
      break;
    case ConnectionRefusal::IncompatibleVersion:
      fail(tr("协议版本不兼容，请检查两台电脑的 Deskflow 版本。"), "core");
      break;
    case ConnectionRefusal::ProtocolError:
      fail(tr("连接协议错误，请检查目标地址和端口。"), "core");
      break;
    }
  });
  connect(&m_core, &CoreProcess::retryIn, this, [this](int seconds) {
    if (!connected() && running())
      record(tr("将在 %1 秒后重试").arg(seconds));
  });
  connect(&m_core, &CoreProcess::logLine, this, [this](const QString &line) {
    if (line.contains("cannot listen for clients", Qt::CaseInsensitive))
      fail(tr("监听失败，请检查本机地址和端口占用。"), "core");
    else if (line.contains("could not resolve address", Qt::CaseInsensitive))
      fail(tr("无法解析主机名，请检查地址或直接输入 IP。"), "core");
    else if (line.contains("failed to connect", Qt::CaseInsensitive) && m_error.isEmpty())
      fail(tr("未能连接目标，请检查网络和对方的共享状态。"), "core");
  });
  connect(&m_core, &CoreProcess::peerFingerprint, this, &QuickController::onFingerprint);
  connect(&m_core, &CoreProcess::unrecognisedClient, this, [this](const QString &name) {
    if (!server() || !running() || !m_pendingClient.isEmpty() || m_rejected.contains(name))
      return;
    if (m_config.useExternalConfig() || m_config.isFull() || !validName(name) || m_config.computerExists(name)) {
      fail(tr("无法自动登记，请检查屏幕配置与设备名称。"));
      return;
    }
    m_pendingClient = name;
    Q_EMIT changed();
  });
  connect(&m_layout, &ScreenLayoutModel::applied, this, &QuickController::applyConfig);
  connect(&m_monitor, &NetworkMonitor::ipAddressesChanged, this, &QuickController::updateDiscovery);
  connect(&m_discovery, &Discovery::changed, this, &QuickController::changed);
  connect(&m_discovery, &Discovery::error, this, [this](const QString &message) {
    m_debugLog.append("discovery", tr("局域网组播不可用，请检查网络接口及 UDP 24801。"), "warning");
    record(tr("局域网发现不可用 · %1").arg(message));
  });
}

QuickController::~QuickController()
{
  shutdown();
}

void QuickController::observeDiagnostics()
{
  connect(&m_firewall, &FirewallCheck::changed, this, [this] {
    m_debugLog.append("system", firewallStatus());
    if (!m_firewall.hint().isEmpty())
      m_debugLog.append("system", m_firewall.hint(), "warning");
    Q_EMIT checksChanged();
  });
  connect(&m_keyboard, &KeyboardCheck::changed, this, [this] {
    m_debugLog.append("core", keyboardStatus());
    if (!keyboardHint().isEmpty())
      m_debugLog.append("core", keyboardHint(), "warning");
    Q_EMIT checksChanged();
  });
  connect(&m_core, &CoreProcess::logLine, &m_keyboard, &KeyboardCheck::coreLine);
  connect(&m_pairing, &Pairing::endpointUnreachable, this, [this](quint16 port) {
    m_unreachablePort = port;
    Q_EMIT checksChanged();
  });
  const auto clearRemoteWarning = [this] {
    if (m_unreachablePort) {
      m_unreachablePort = 0;
      Q_EMIT checksChanged();
    }
  };
  connect(&m_pairing, &Pairing::paired, this, clearRemoteWarning);
  connect(&m_pairing, &Pairing::authenticated, this, clearRemoteWarning);
  connect(&m_pairing, &Pairing::response, this, clearRemoteWarning);
  connect(&m_pairing, &Pairing::inputOpened, this, clearRemoteWarning);
  connect(&m_core, &CoreProcess::connectionStateChanged, this, [clearRemoteWarning](ConnectionState state) {
    if (state == ConnectionState::Connected)
      clearRemoteWarning();
  });
  // Deliberately separate from history(), which includes peer names.
  connect(&m_pairing, &Pairing::diagnostic, this, [this](const QString &level, const QString &text) {
    m_debugLog.append("pairing", text, level);
  });
  connect(&m_core, &CoreProcess::logLine, &m_debugLog, &DebugLog::coreLine);
  connect(&m_core, &CoreProcess::processStateChanged, this, [this](ProcessState state) {
    m_debugLog.append(
        "core", tr("%1进程 · %2")
                    .arg(
                        server() ? tr("服务端") : tr("客户端"),
                        QString::fromLatin1(QMetaEnum::fromType<ProcessState>().valueToKey(int(state)))
                    )
    );
  });
  connect(&m_core, &CoreProcess::connectionStateChanged, this, [this](ConnectionState state) {
    m_debugLog.append(
        "core",
        tr("键鼠连接 · %1").arg(QString::fromLatin1(QMetaEnum::fromType<ConnectionState>().valueToKey(int(state))))
    );
  });
  connect(&m_core, &CoreProcess::secureSocket, this, [this](bool enabled) {
    m_debugLog.append("core", enabled ? tr("键鼠 TLS 已启用。") : tr("未建立安全连接。"), enabled ? "info" : "warning");
  });
  connect(&m_core, &CoreProcess::connectedClientsChanged, this, [this](const QStringList &clients) {
    m_debugLog.append("core", tr("在线客户端数量 · %1").arg(clients.size()));
  });
  connect(&m_core, &CoreProcess::controlAvailableChanged, this, [this] {
    m_debugLog.append("ipc", m_core.canControl() ? tr("控制通道可用。") : tr("控制通道已关闭。"));
  });
  connect(&m_core, &CoreProcess::retryIn, this, [this](int seconds) {
    if (running() && !connected())
      m_debugLog.append("core", tr("将在 %1 秒后重试。").arg(seconds), "warning");
  });
  connect(&m_discovery, &Discovery::changed, this, [this] {
    m_debugLog.append("discovery", tr("发现列表更新 · %1 台设备。").arg(m_discovery.nearby().size()));
  });
  connect(&m_transfers, &Transfers::changed, this, [this, last = QString()]() mutable {
    // Transfers::status() only reports a phase. Never log the transfer
    // title, path, peer, payload, byte count or forwarded error string.
    const auto failed = !m_transfers.error().isEmpty();
    const auto phase = failed ? tr("投送失败，请检查连接与接收权限。") : m_transfers.status();
    if (phase != last && !phase.isEmpty())
      m_debugLog.append("transfer", phase, failed ? "error" : "info");
    last = phase;
  });
}

void QuickController::initialize()
{
  if (m_shutdown || m_initialized)
    return;
  m_initialized = true;
  m_debugLog.append("system", tr("DeskLink 已启动。仅保留本次运行的诊断摘要。"));
#ifdef Q_OS_MACOS
  m_permissionStatus = macInputPermissionStatus();
  m_inputCheck.setInterval(3000);
  connect(&m_inputCheck, &QTimer::timeout, this, [this] {
    if (running() && server())
      m_keyboard.refresh(true, true);
  });
  m_inputCheck.start();
#endif
  m_keyboard.refresh(running(), server());
  connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
    if (state == Qt::ApplicationActive && !m_shutdown) {
#ifdef Q_OS_MACOS
      m_permissionStatus = macInputPermissionStatus();
#endif
      m_keyboard.refresh(running(), server());
      refreshFirewall();
      Q_EMIT changed();
    }
  });
  m_workspaces.monitorScreens();
  configurePairing();
  m_monitor.startMonitoring();
}

void QuickController::shutdown()
{
  if (m_shutdown)
    return;
  m_shutdown = true;
  m_inputCheck.stop();
  m_monitor.stopMonitoring();
  m_discovery.stop();
  m_transfers.cancel();
  m_inputLink.stop();
  m_pairing.stop();
  m_stopping = true;
  m_core.cleanup();
}

QString QuickController::localName() const
{
  return Settings::value(Settings::Core::ComputerName).toString();
}

QString QuickController::addresses() const
{
  return NetworkMonitor::validAddresses().join(" · ");
}

QString QuickController::primaryAddress() const
{
  return NetworkMonitor::primaryAddress();
}

QString QuickController::host() const
{
  return Settings::value(Settings::Client::RemoteHost).toString();
}

bool QuickController::server() const
{
  return m_core.mode() == Settings::Server;
}

bool QuickController::running() const
{
  return m_core.processState() != ProcessState::Stopped;
}

bool QuickController::connected() const
{
  return m_core.isStarted() && m_core.connectionState() == ConnectionState::Connected;
}

QString QuickController::status() const
{
  switch (m_core.processState()) {
  case ProcessState::Stopped:
    return tr("未启动");
  case ProcessState::Starting:
    return tr("正在启动核心");
  case ProcessState::Stopping:
    return tr("正在停止");
  case ProcessState::RetryPending:
    return tr("等待重试");
  case ProcessState::Started:
    break;
  }
  switch (m_core.connectionState()) {
  case ConnectionState::Connected:
    return server() ? tr("已连接 · 共享本机键鼠") : tr("已连接 · 使用对方的键鼠");
  case ConnectionState::Listening:
    return tr("正在监听 · 等待设备连接");
  case ConnectionState::Connecting:
    return server() ? tr("核心已启动 · 等待监听") : tr("正在连接");
  default:
    return tr("核心已启动 · 未连接");
  }
}

bool QuickController::validName(const QString &name)
{
  static const QRegularExpression part(R"(\A[A-Za-z0-9_](?:[A-Za-z0-9_-]*[A-Za-z0-9_])?\z)");
  if (name.size() > 255 || name.startsWith('_') || name.endsWith('_'))
    return false;
  for (const auto &label : name.split('.')) {
    if (!part.match(label).hasMatch())
      return false;
  }
  return true;
}

bool QuickController::validAddress(const QString &address)
{
  QHostAddress ip;
  if (ip.setAddress(address)) {
    if (ip.isNull() || ip.isMulticast() || ip == QHostAddress::AnyIPv4 || ip == QHostAddress::AnyIPv6 ||
        ip == QHostAddress::Broadcast)
      return false;
    if (ip.protocol() == QAbstractSocket::IPv4Protocol)
      return ip.toString() == address;
    return (!ip.isLinkLocal() || !ip.scopeId().isEmpty()) && !address.contains(',') &&
           !address.contains(QRegularExpression(R"(\s)"));
  }
  if (address.size() > 253 || address.contains('_') || !validName(address) ||
      !address.contains(QRegularExpression("[A-Za-z]")))
    return false;
  for (const auto &label : address.split('.')) {
    if (label.size() > 63)
      return false;
  }
  return true;
}

bool QuickController::fail(const QString &message, const QString &category)
{
  // Only static application-authored errors belong in the export. Callers
  // forwarding another subsystem's text must pass an empty category.
  if (!category.isEmpty())
    m_debugLog.append(category, message, "error");
  m_error = message;
  record(message);
  return false;
}

void QuickController::record(const QString &message)
{
  const auto entry = QTime::currentTime().toString("HH:mm:ss  ") + message;
  if (m_history.isEmpty() || m_history.first() != entry)
    m_history.prepend(entry);
  if (m_history.size() > 60)
    m_history.removeLast();
  Q_EMIT changed();
}

QString QuickController::fingerprint() const
{
  if (!QFileInfo::exists(Settings::value(Settings::Security::Certificate).toString()))
    return {};
  return formatSSLFingerprint(TlsUtility::certFingerprint());
}

bool QuickController::prepare(Settings::CoreMode mode)
{
  if (m_shutdown || running())
    return fail(tr("请先停止当前连接。"));
  if (!Settings::isWritable() || !validName(localName()))
    return fail(tr("请检查配置写入权限和本机设备名称。"));
  if (!TlsUtility::isEnabled() || !Settings::value(Settings::Security::CheckPeers).toBool())
    return fail(tr("请在经典界面启用 TLS 和对端指纹验证后再连接。"));
  if (mode == Settings::Server && m_config.useExternalConfig() && !Settings::isServerConfigFileReadable())
    return fail(tr("外部屏幕配置不可读。"));
  if (!ensureCertificate() || fingerprint().isEmpty())
    return fail(tr("本机证书不可用，请在经典界面检查证书设置。"));
  if (!m_authorizeInput())
    return fail(tr("请在系统设置的「隐私与安全性 → 辅助功能」中允许 DeskLink，然后重试。"));
  m_inputLink.stop();
  m_core.setMode(mode);
  m_error.clear();
  m_rejected.clear();
  return true;
}

bool QuickController::launch()
{
  Settings::setValue(Settings::Core::CoreMode, m_core.mode());
  Settings::save(false);
  m_core.start();
  return running();
}

bool QuickController::startClient(const QString &address)
{
  const QString target = address.trimmed();
  if (!validAddress(target))
    return fail(tr("请输入有效的 IP 地址或主机名。"));
  if (!prepare(Settings::Client))
    return false;
  Settings::setValue(Settings::Client::RemoteHost, target);
  m_core.setAddress(target);
  return launch();
}

bool QuickController::startServer()
{
  if (!prepare(Settings::Server))
    return false;
  if (!m_config.useExternalConfig()) {
    if (!m_config.ensureServer())
      return fail(tr("屏幕配置中没有本机位置，请在经典界面检查排列。"));
    m_config.commit();
    Settings::proxy().sync();
    refreshConfig();
  }
  return launch();
}

void QuickController::stop()
{
  if (!running() || m_core.processState() == ProcessState::Stopping)
    return;
  m_stopping = true;
  m_inputLink.stop();
  m_core.stop();
}

QString QuickController::trustPath() const
{
  return server() ? Settings::tlsTrustedClientsDb() : Settings::tlsTrustedServersDb();
}

void QuickController::onFingerprint(const QString &text)
{
  static const QRegularExpression sha256(R"(\A[0-9A-Fa-f]{64}\z)");
  if (!m_core.isStarted() || !m_peerFingerprint.isEmpty() || m_rejected.contains(text))
    return;
  if (!sha256.match(text).hasMatch()) {
    fail(tr("收到无效的设备指纹。"), "core");
    return;
  }
  FingerprintDatabase db;
  db.read(trustPath());
  const Fingerprint peer{QCryptographicHash::Sha256, QByteArray::fromHex(text.toLatin1())};
  if (db.isTrusted(peer))
    return;
  m_peerFingerprint = formatSSLFingerprint(peer.data);
  Q_EMIT changed();
}

void QuickController::trustPeer(bool accepted)
{
  if (m_peerFingerprint.isEmpty() || !m_core.isStarted())
    return;
  const auto text = std::exchange(m_peerFingerprint, QString()).remove(':');
  if (!accepted) {
    m_rejected.append(text);
    if (!server())
      stop();
    fail(tr("未信任该设备。"), "core");
    return;
  }
  if (!addPin(trustPath(), {QCryptographicHash::Sha256, QByteArray::fromHex(text.toLatin1())})) {
    fail(tr("无法写入设备信任库。"), "core");
    return;
  }
  m_error.clear();
  record(tr("已信任设备指纹，等待重新连接"));
  if (!server()) {
    m_stopping = true;
    m_core.restart();
  }
}

void QuickController::registerClient(bool accepted)
{
  if (m_pendingClient.isEmpty())
    return;
  const auto name = std::exchange(m_pendingClient, QString());
  if (!accepted) {
    m_rejected.append(name);
    Q_EMIT changed();
    return;
  }
  if (!server() || !m_core.isStarted() || m_config.useExternalConfig() || !Settings::isWritable()) {
    fail(tr("无法修改当前屏幕配置。"));
    return;
  }
  m_config.addClient(name);
  m_config.commit();
  Settings::proxy().sync();
  refreshConfig();
  m_stopping = true;
  m_core.restart();
}

bool QuickController::renameComputer(const QString &name)
{
  if (running() || pairing() || m_transfers.active() || m_config.useExternalConfig() || !Settings::isWritable())
    return fail(tr("请先停止连接并确认使用可写的内置配置。"));
  if (name == localName())
    return true;
  if (!validName(name) || m_config.computerExists(name))
    return fail(tr("名称无效或已占用，请使用字母、数字、短横线、点或下划线。"));
  const auto oldName = localName();
  Settings::setValue(Settings::Core::ComputerName, name);
  m_config.updateServerName();
  Settings::proxy().remove("computer_" + oldName);
  m_config.commit();
  Settings::proxy().sync();
  refreshConfig();
  m_error.clear();
  if (m_initialized)
    configurePairing();
  return true;
}

QString QuickController::theme() const
{
  return m_preferences.value("theme", "auto").toString();
}

void QuickController::setTheme(const QString &value)
{
  if (value == "auto" || value == "light" || value == "dark") {
    m_preferences.setValue("theme", value);
    Q_EMIT changed();
  }
}

QVariantList QuickController::devices() const
{
  QVariantList result;
  QStringList names;
  for (const auto &peer : m_pairing.peers()) {
    names.append(peer.name);
    const bool online = connected() && (server() ? m_clients.contains(peer.name) : host() == peer.host);
    result.append(QVariantMap{{"name", peer.name}, {"host", peer.host}, {"online", online}, {"paired", true}});
  }
  if (!host().isEmpty() && !m_pairing.peer(host()).port) {
    result.append(
        QVariantMap{{"name", host()}, {"host", host()}, {"online", !server() && connected()}, {"paired", false}}
    );
  }
  QStringList known = m_clients;
  for (const auto &computer : m_config.computers()) {
    if (!computer.isNull() && !computer.isServer() && !known.contains(computer.name()))
      known.append(computer.name());
  }
  for (const auto &name : known) {
    if (!names.contains(name))
      result.append(
          QVariantMap{
              {"name", name}, {"host", ""}, {"online", m_clients.contains(name) && connected()}, {"paired", false}
          }
      );
  }
  return result;
}

void QuickController::refreshConfig()
{
  m_layout.refresh();
  m_workspaces.refresh();
  m_shortcuts.refresh();
  m_clipboard.refresh();
  Q_EMIT changed();
}

void QuickController::applyConfig()
{
  refreshConfig();
  if (server() && m_core.isStarted()) {
    m_stopping = true;
    m_core.restart();
  }
  record(tr("已保存共享配置"));
}

void QuickController::configurePairing()
{
  const auto path = Settings::value(Settings::Security::Certificate).toString();
  if (!TlsUtility::isEnabled() || !Settings::value(Settings::Security::CheckPeers).toBool() || !ensureCertificate() ||
      !QDir().mkpath(Settings::tlsDir())) {
    m_pairing.stop();
    fail(tr("设备码不可用，请检查 TLS、对端指纹验证和本机证书。"), "pairing");
  } else {
    m_pairing.listen(localName(), path, visibleToPeers() ? QHostAddress::AnyIPv4 : QHostAddress::Null);
  }
  updateDiscovery();
}

void QuickController::updateDiscovery()
{
  m_discoveryAvailable = m_discovery.start(localName(), m_pairing.port());
  if (m_initialized && !m_shutdown)
    refreshFirewall();
  m_debugLog.append("discovery", networkStatus(), m_discoveryAvailable ? "info" : "warning");
  Q_EMIT changed();
}

QVariantList QuickController::nearby() const
{
  auto list = m_discovery.nearby();
  list.removeIf([this](const QVariant &item) {
    return m_pairing.peer(item.toMap().value("host").toString()).port != 0;
  });
  return list;
}

bool QuickController::visibleToPeers() const
{
  return m_preferences.value("visible", true).toBool();
}

void QuickController::setVisibleToPeers(bool value)
{
  if (m_inputLink.active()) {
    fail(tr("正在使用备用键鼠通道，请先断开连接再修改可见性。"), "core");
    return;
  }
  if (m_transfers.active() || pairing()) {
    fail(tr("请等待当前请求结束。"));
    return;
  }
  m_preferences.setValue("visible", value);
  configurePairing();
}

void QuickController::rescan()
{
  m_debugLog.append("discovery", tr("重新扫描局域网。"));
  if (!m_discoveryAvailable)
    updateDiscovery();
  else
    m_discovery.rescan();
}

QString QuickController::deviceCode() const
{
  return m_pairing.code();
}

void QuickController::copyCode()
{
  if (!deviceCode().isEmpty())
    QGuiApplication::clipboard()->setText(deviceCode());
}

bool QuickController::sendClipboardText(const QString &name)
{
  return sendClipboard(name, "text");
}

bool QuickController::sendClipboard(const QString &name, const QString &format)
{
  if (!server() || !connected() || !m_clients.contains(name) || m_transfers.active() || pairing())
    return fail(tr("请先连接这台电脑，并等待当前投送结束。"));
  for (const auto &peer : m_pairing.peers()) {
    if (peer.name == name) {
      if (!m_clipboard.sendCurrent(name, format, peer.host, m_transfers))
        return fail(m_clipboard.error(), {});
      return true;
    }
  }
  return fail(tr("请先用设备码配对，再手动发送剪贴板内容。"));
}

bool QuickController::pair(const QString &address, int port, const QString &password)
{
  if (port < 1 || port > 65535 || pairing()) {
    m_pairingError = pairing() ? tr("请等待当前请求结束。") : tr("配对端口无效。");
    Q_EMIT pairingFailed(m_pairingError);
    return false;
  }
  m_pairingRequested = true;
  m_pairingError.clear();
  m_pairingStatus.clear();
  m_error.clear();
  return m_pairing.pair(address.trimmed(), static_cast<quint16>(port), password);
}

bool QuickController::preferLocalKeyboard(const QString &address) const
{
  if (running())
    return server();
  const auto peer = m_pairing.peer(address);
  return server() && !peer.name.isEmpty() && m_config.computerExists(peer.name);
}

void QuickController::forgetPeer(const QString &address)
{
  if (running() || m_transfers.active() || pairing()) {
    fail(tr("断开连接并结束投送后才能取消配对。"));
    return;
  }
  if (m_pairing.forget(address)) {
    if (host() == address)
      Settings::setValue(Settings::Client::RemoteHost);
    record(tr("已取消配对"));
  }
}

bool QuickController::inputFallbackAvailable(bool serve) const
{
  if (!core::ipc::InputFallback::allowed())
    return false;
  if (!serve)
    return true;
  const auto bind = Settings::value(Settings::Core::Interface).toString().trimmed();
  const QHostAddress address(bind);
  const auto port = Settings::value(Settings::Core::Port).toUInt();
  return !m_config.useExternalConfig() && port > 0 && port <= 65535 &&
         (bind.isEmpty() || address == QHostAddress::AnyIPv4 || address == QHostAddress::LocalHost);
}

bool QuickController::connectPeer(const QString &address, bool localKeyboard)
{
  m_pairingError.clear();
  if (pairing() || (running() && !(server() && localKeyboard && m_core.isStarted())))
    return fail(tr("请等待当前请求完成，或停止正在使用的连接。"));
  if (!running() && !prepare(localKeyboard ? Settings::Server : Settings::Client))
    return false;
  m_pairingStatus.clear();
  m_debugLog.append("pairing", localKeyboard ? tr("请求共享本机键鼠。") : tr("请求使用对方键鼠。"));
  m_roleHost = address;
  m_requestedRole = localKeyboard ? "server" : "client";
  return m_pairing.request(
      address, {{"type", "connect"},
                {"localKeyboard", localKeyboard},
                {"inputFallback", inputFallbackAvailable(localKeyboard) ? 1 : 0},
                {"port", Settings::value(Settings::Core::Port).toInt()}}
  );
}

bool QuickController::activatePeer(const Pairing::Peer &peer, bool localKeyboard, bool inputFallback)
{
  const bool extending = localKeyboard && server() && m_core.isStarted();
  if (!extending && !prepare(localKeyboard ? Settings::Server : Settings::Client))
    return false;
  if (!TlsUtility::isEnabled() || !Settings::value(Settings::Security::CheckPeers).toBool() ||
      peer.certificate.isEmpty() || peer.name == localName())
    return fail(tr("设备身份无效，请重新配对。"), "pairing");

  bool modified = false;
  if (localKeyboard && !m_config.useExternalConfig() && !m_config.computerExists(peer.name)) {
    if (m_config.isFull() || !m_config.ensureServer())
      return fail(tr("没有可用的屏幕位置。"));
    m_config.addClient(peer.name);
    modified = true;
  }
  // Only the exact leaf from the mutually authenticated role request is admitted.
  const Fingerprint pin{QCryptographicHash::Sha256, peer.fingerprint()};
  if (!addPin(trustPath(), pin))
    return fail(tr("无法保存已验证的设备指纹。"), "pairing");
  if (localKeyboard && !m_config.useExternalConfig()) {
    m_config.commit();
    Settings::proxy().sync();
    refreshConfig();
  } else if (!localKeyboard) {
    Settings::setValue(Settings::Client::RemoteHost, peer.host);
    m_core.setAddress(peer.host);
    if (inputFallback)
      m_core.setInputFallbackPort(m_inputLink.listen(peer));
  }
  if (inputFallback && localKeyboard && inputFallbackAvailable(true))
    m_inputLink.allowClient(peer);
  if (extending) {
    if (modified)
      applyConfig();
    return true;
  }
  return launch();
}

void QuickController::onRequest(const Pairing::Peer &peer, SecureChannel *channel, const QJsonObject &message)
{
  const auto type = message.value("type").toString();
  if (type == "offer") {
    m_transfers.incoming(peer.name, channel, message);
    return;
  }

  bool accepted = false;
  bool inputFallback = false;
  if (type == "input-v1") {
    const auto state = m_core.connectionState();
    if (server() && m_core.isStarted() && !m_stopping && inputFallbackAvailable(true) &&
        (state == ConnectionState::Listening || state == ConnectionState::Connected) &&
        m_config.computerExists(peer.name) &&
        m_inputLink.accept(peer, channel, Settings::value(Settings::Core::Port).toUInt()))
      return;
    m_debugLog.append("core", tr("此设备未在当前会话中获准使用备用键鼠通道。"), "warning");
  } else if (
      type == "connect" && message.value("localKeyboard").isBool() &&
      message.value("port").toInt() == Settings::value(Settings::Core::Port).toInt()
  ) {
    const bool serve = !message.value("localKeyboard").toBool();
    inputFallback = message.value("inputFallback").toInt() == 1 && inputFallbackAvailable(serve);
    if (serve && !inputFallback && message.value("inputFallback").toInt() == 1)
      m_debugLog.append("core", tr("当前服务模式、指定网卡或外部布局不支持备用通道，将只尝试直连。"), "warning");
    accepted = activatePeer(peer, serve, inputFallback);
    m_debugLog.append(
        "pairing", accepted ? tr("已接受键鼠连接请求。") : tr("本机未能切换键鼠角色。"), accepted ? "info" : "error"
    );
  } else if (type == "identify") {
    const int number = message.value("number").toInt();
    if (number >= 2 && number <= 33) {
      Q_EMIT showIndicator(localName(), number);
      accepted = true;
    }
  }
  QJsonObject reply{{"accepted", accepted}};
  if (inputFallback && accepted)
    reply.insert("inputFallback", 1);
  channel->write(QJsonDocument(reply).toJson(QJsonDocument::Compact));
  channel->close();
}

void QuickController::setIndicators(bool enabled)
{
  m_preferences.setValue("indicators", enabled);
  Q_EMIT changed();
}

void QuickController::setEdgeGlow(bool enabled)
{
  m_preferences.setValue("edgeGlow", enabled);
  Q_EMIT changed();
}

bool QuickController::switchControl(const QString &name)
{
  if (!canSwitchControl() || (name != localName() && !m_clients.contains(name)))
    return fail(tr("请在共享键鼠的电脑上选择在线设备。"));
  if (name == m_controlTarget)
    return true;
  if (!m_core.switchControl(name))
    return fail(tr("核心未能接收切换请求。"), "ipc");
  record(tr("已请求切换至 %1").arg(name));
  return true;
}

bool QuickController::canTryShortcut(int index) const
{
  if (!canSwitchControl() || m_config.useExternalConfig())
    return false;
  const auto row = m_shortcuts.rows().value(index).toMap();
  const auto action = row.value("action").toString();
  const auto target = row.value("target").toString();
  return !action.isEmpty() && (m_clients.contains(target) || (target == localName() && action == "switch"));
}

bool QuickController::tryShortcut(int index)
{
  if (!canTryShortcut(index))
    return fail(tr("这项快捷操作不可用，请检查桌面共享和目标设备。"));
  const auto row = m_shortcuts.rows().at(index).toMap();
  const auto target = row.value("target").toString();
  if (!m_core.tryShortcut(target, row.value("action").toString()))
    return fail(tr("核心未能接收快捷操作。"), "ipc");
  record(tr("已请求在 %1 试用快捷操作").arg(target));
  return true;
}

int QuickController::indicatorColor(const QString &name) const
{
  return m_preferences.value("colors/" + name, 0).toInt();
}

void QuickController::setIndicatorColor(const QString &name, int index)
{
  if (validName(name) && index >= 0 && index < 5) {
    m_preferences.setValue("colors/" + name, index);
    Q_EMIT changed();
  }
}

void QuickController::refreshFirewall()
{
  const auto port = Settings::value(Settings::Core::Port).toUInt();
  m_firewall.refresh(port > 0 && port <= 65535 ? quint16(port) : 24800, m_pairing.port() != 0, running() && server());
}

QString QuickController::firewallHint() const
{
  if (m_unreachablePort)
    return tr("上次未收到对方 TCP %1 的响应。请检查对方的防火墙和局域网隔离设置，或让对方发起配对。")
        .arg(m_unreachablePort);
  return m_firewall.hint();
}

void QuickController::diagnose()
{
  if (m_shutdown)
    return;
  refreshFirewall();
  m_keyboard.refresh(running(), server());
  m_debugLog.append("system", tr("正在检查核心文件、网络、TLS 和配置。"));
#ifdef Q_OS_MACOS
  m_permissionStatus = macInputPermissionStatus();
#endif
  if (!QFileInfo(QCoreApplication::applicationDirPath() + "/" + kCoreBinName).isExecutable())
    fail(tr("找不到可执行的 deskflow-core，请检查安装目录。"));
  else if (!Settings::isWritable() || (m_config.useExternalConfig() && !Settings::isServerConfigFileReadable()))
    fail(tr("无法读取或写入配置，请检查文件权限。"));
  else if (
      !TlsUtility::isEnabled() || !Settings::value(Settings::Security::CheckPeers).toBool() ||
      !TlsUtility::isCertValid()
  )
    fail(tr("请在经典界面检查 TLS、指纹验证和证书文件。"));
  else if (addresses().isEmpty())
    fail(tr("未找到可用网络地址。"));
  else {
    if (!running())
      m_error.clear();
    if (visibleToPeers() && !m_pairing.port() && !pairing() && !m_transfers.active())
      configurePairing();
    rescan();
    m_debugLog.append("system", tr("本机核心、网络接口和证书检查通过，防火墙及键盘状态单独显示。"));
    m_debugLog.append("discovery", networkStatus());
    record(tr("已检查本机网络、证书与核心文件 · %1").arg(status()));
  }
}

QString QuickController::networkStatus() const
{
  const auto discovery = discoveryAvailable() ? tr("发现已开启") : tr("发现不可用");
  const auto pairing = !visibleToPeers()  ? tr("本机已隐藏")
                       : m_pairing.port() ? tr("配对端口 %1").arg(m_pairing.port())
                                          : tr("配对未监听");
  return tr("%1 · %2 · 键鼠端口 %3")
      .arg(discovery, pairing, QString::number(Settings::value(Settings::Core::Port).toUInt()));
}

void QuickController::requestInputAccess()
{
#ifdef Q_OS_MACOS
  const bool trusted = m_authorizeInput();
  m_keyboard.refresh(running(), server());
  m_permissionStatus = macInputPermissionStatus();
  record(trusted ? tr("已授权本应用使用辅助功能。") : tr("请检查系统设置中的辅助功能授权，返回后重新检测。"));
#endif
}

void QuickController::identify()
{
  if (pairing())
    return;
  m_identifyQueue.clear();
  m_identifyNumber = 1;
  Q_EMIT showIndicator(localName(), 1);
  for (const auto &item : devices()) {
    const auto device = item.toMap();
    if (!device.value("online").toBool())
      continue;
    if (device.value("paired").toBool())
      m_identifyQueue.append(device.value("host").toString());
    else
      fail(tr("旧版手动连接不支持远程屏幕识别。"));
  }
  identifyNext();
}

void QuickController::identifyNext()
{
  if (!m_identifyQueue.isEmpty() && !pairing())
    m_pairing.request(m_identifyQueue.takeFirst(), {{"type", "identify"}, {"number", ++m_identifyNumber}});
}

} // namespace deskflow::gui
