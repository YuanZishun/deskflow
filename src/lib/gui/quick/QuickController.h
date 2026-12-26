/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "ClipboardPolicy.h"
#include "DebugLog.h"
#include "Discovery.h"
#include "FirewallCheck.h"
#include "InputLink.h"
#include "KeyboardCheck.h"
#include "Pairing.h"
#include "ScreenLayoutModel.h"
#include "Shortcuts.h"
#include "Transfers.h"
#include "Workspaces.h"
#include "gui/core/CoreProcess.h"
#include "gui/core/NetworkMonitor.h"

#include <QSettings>

namespace deskflow::gui {

class QuickController : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QString localName READ localName NOTIFY changed)
  Q_PROPERTY(QString addresses READ addresses NOTIFY changed)
  Q_PROPERTY(QString primaryAddress READ primaryAddress NOTIFY changed)
  Q_PROPERTY(QString host READ host NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(bool running READ running NOTIFY changed)
  Q_PROPERTY(bool server READ server NOTIFY changed)
  Q_PROPERTY(bool connected READ connected NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QStringList clients READ clients NOTIFY changed)
  Q_PROPERTY(QStringList history READ history NOTIFY changed)
  Q_PROPERTY(QObject *debugLog READ debugLog CONSTANT)
  Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed)
  Q_PROPERTY(QString peerFingerprint READ peerFingerprint NOTIFY changed)
  Q_PROPERTY(QString pendingClient READ pendingClient NOTIFY changed)
  Q_PROPERTY(QString theme READ theme NOTIFY changed)
  Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
  Q_PROPERTY(QObject *layout READ layout CONSTANT)
  Q_PROPERTY(bool discoveryAvailable READ discoveryAvailable NOTIFY changed)
  Q_PROPERTY(bool visibleToPeers READ visibleToPeers NOTIFY changed)
  Q_PROPERTY(QVariantList nearby READ nearby NOTIFY changed)
  Q_PROPERTY(QObject *workspaces READ workspaces CONSTANT)
  Q_PROPERTY(QObject *shortcuts READ shortcuts CONSTANT)
  Q_PROPERTY(QObject *clipboard READ clipboard CONSTANT)
  Q_PROPERTY(QObject *transfers READ transfers CONSTANT)
  Q_PROPERTY(bool indicators READ indicators WRITE setIndicators NOTIFY changed)
  Q_PROPERTY(bool edgeGlow READ edgeGlow WRITE setEdgeGlow NOTIFY changed)
  Q_PROPERTY(bool canSwitchControl READ canSwitchControl NOTIFY changed)
  Q_PROPERTY(QString permissionStatus READ permissionStatus NOTIFY changed)
  Q_PROPERTY(QString networkStatus READ networkStatus NOTIFY changed)
  Q_PROPERTY(QString firewallStatus READ firewallStatus NOTIFY checksChanged)
  Q_PROPERTY(QString firewallHint READ firewallHint NOTIFY checksChanged)
  Q_PROPERTY(QString keyboardStatus READ keyboardStatus NOTIFY checksChanged)
  Q_PROPERTY(QString keyboardHint READ keyboardHint NOTIFY checksChanged)
  Q_PROPERTY(QString controlTarget READ controlTarget NOTIFY changed)
  Q_PROPERTY(bool pairing READ pairing NOTIFY changed)
  Q_PROPERTY(QString pairingError READ pairingError NOTIFY changed)
  Q_PROPERTY(QString pairingStatus READ pairingStatus NOTIFY changed)
  Q_PROPERTY(QString deviceCode READ deviceCode NOTIFY changed)

public:
  QuickController();
  ~QuickController() override;
  void initialize();
  void shutdown();

  QString error() const
  {
    return m_error;
  }
  QStringList clients() const
  {
    return m_clients;
  }
  QStringList history() const
  {
    return m_history;
  }
  QString peerFingerprint() const
  {
    return m_peerFingerprint;
  }
  QString pendingClient() const
  {
    return m_pendingClient;
  }
  bool discoveryAvailable() const
  {
    return m_discoveryAvailable;
  }
  QString localName() const;
  QString addresses() const;
  QString primaryAddress() const;
  QString host() const;
  QString status() const;
  bool running() const;
  bool server() const;
  bool connected() const;
  QString fingerprint() const;
  QString theme() const;
  QVariantList devices() const;
  QObject *debugLog()
  {
    return &m_debugLog;
  }
  QObject *layout()
  {
    return &m_layout;
  }
  QObject *workspaces()
  {
    return &m_workspaces;
  }
  QObject *shortcuts()
  {
    return &m_shortcuts;
  }
  QObject *clipboard()
  {
    return &m_clipboard;
  }
  QObject *transfers()
  {
    return &m_transfers;
  }
  bool indicators() const
  {
    return m_preferences.value("indicators", true).toBool();
  }
  void setIndicators(bool enabled);
  bool edgeGlow() const
  {
    return m_preferences.value("edgeGlow", true).toBool();
  }
  void setEdgeGlow(bool enabled);
  QString networkStatus() const;
  QString firewallStatus() const
  {
    return m_firewall.status();
  }
  QString firewallHint() const;
  QString keyboardStatus() const
  {
    return m_keyboard.status();
  }
  QString keyboardHint() const
  {
    return m_keyboard.hint();
  }
  Q_INVOKABLE void requestInputAccess();
  bool canSwitchControl() const
  {
    return m_core.canControl();
  }
  QString permissionStatus() const
  {
    return m_permissionStatus;
  }
  Q_INVOKABLE bool switchControl(const QString &name);
  Q_INVOKABLE bool canTryShortcut(int index) const;
  Q_INVOKABLE bool tryShortcut(int index);
  Q_INVOKABLE int indicatorColor(const QString &name) const;
  Q_INVOKABLE void setIndicatorColor(const QString &name, int index);
  Q_INVOKABLE void diagnose();
  QString controlTarget() const
  {
    return m_controlTarget;
  }
  QString pairingError() const
  {
    return m_pairingError;
  }
  QString pairingStatus() const
  {
    return pairing() ? m_pairingStatus : QString();
  }
  bool pairing() const
  {
    return m_pairing.busy();
  }
  bool visibleToPeers() const;
  QVariantList nearby() const;
  QString deviceCode() const;

  Q_INVOKABLE bool startClient(const QString &address);
  Q_INVOKABLE bool startServer();
  Q_INVOKABLE void stop();
  Q_INVOKABLE void trustPeer(bool accepted);
  Q_INVOKABLE void registerClient(bool accepted);
  Q_INVOKABLE void setTheme(const QString &value);
  Q_INVOKABLE bool renameComputer(const QString &name);
  Q_INVOKABLE void setVisibleToPeers(bool value);
  Q_INVOKABLE void rescan();
  Q_INVOKABLE void copyCode();
  Q_INVOKABLE bool sendClipboardText(const QString &name);
  Q_INVOKABLE bool sendClipboard(const QString &name, const QString &format);
  Q_INVOKABLE void identify();
  Q_INVOKABLE bool pair(const QString &host, int port, const QString &password);
  Q_INVOKABLE bool preferLocalKeyboard(const QString &host) const;
  Q_INVOKABLE bool connectPeer(const QString &host, bool localKeyboard);
  Q_INVOKABLE void forgetPeer(const QString &host);

  Q_INVOKABLE static bool validAddress(const QString &address);
  static bool validName(const QString &name);

Q_SIGNALS:
  void changed();
  void checksChanged();
  void paired(const QString &name, const QString &host);
  void pairingFailed(const QString &message);
  void peerConnectionResult(const QString &host, bool accepted, const QString &message);
  void showIndicator(const QString &name, int number);

private:
  friend class QuickSessionTests;
  // The input process and its platform permission check are one boundary.
  // Only the default, native binding is exposed to the application.
  QuickController(const QString &program, const QString &endpoint, bool (*authorizeInput)());
  bool prepare(Settings::CoreMode mode);
  bool launch();
  void onFingerprint(const QString &text);
  QString trustPath() const;
  bool fail(const QString &message, const QString &category = QStringLiteral("system"));
  void observeDiagnostics();
  void refreshFirewall();
  bool inputFallbackAvailable(bool serve) const;
  void record(const QString &message);
  void updateDiscovery();
  void configurePairing();
  void refreshConfig();
  void applyConfig();
  bool activatePeer(const Pairing::Peer &peer, bool localKeyboard, bool inputFallback);
  void onRequest(const Pairing::Peer &peer, SecureChannel *channel, const QJsonObject &message);
  void identifyNext();

  DebugLog m_debugLog;
  FirewallCheck m_firewall;
  KeyboardCheck m_keyboard;
  quint16 m_unreachablePort = 0;
  QTimer m_inputCheck;
  // CoreProcess and the editor borrow this configuration.
  ServerConfig m_config;
  ScreenLayoutModel m_layout{m_config};
  CoreProcess m_core;
  bool (*const m_authorizeInput)();
  NetworkMonitor m_monitor;
  Discovery m_discovery;
  Workspaces m_workspaces{m_config};
  Shortcuts m_shortcuts{m_config};
  ClipboardPolicy m_clipboard{m_config};
  Pairing m_pairing{Settings::tlsDir()};
  InputLink m_inputLink{m_pairing, m_debugLog};
  Transfers m_transfers;
  std::optional<quint64> m_transferRequest;
  QStringList m_identifyQueue;
  int m_identifyNumber = 1;
  QString m_controlTarget;
  QString m_permissionStatus;
  QString m_pairingError;
  QString m_pairingStatus;
  bool m_pairingRequested = false;
  QString m_roleHost;
  QString m_requestedRole;
  bool m_initialized = false;
  QSettings m_preferences{Settings::settingsPath() + "/quick.ini", QSettings::IniFormat};
  QString m_error;
  QStringList m_history;
  QStringList m_clients;
  QString m_peerFingerprint;
  QString m_pendingClient;
  QStringList m_rejected;
  bool m_discoveryAvailable = false;
  bool m_stopping = false;
  bool m_shutdown = false;
};

} // namespace deskflow::gui
