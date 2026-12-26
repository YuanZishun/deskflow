/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#pragma once

#include <QProcess>
#include <functional>

namespace deskflow::gui {

// Read-only, local checks. A local rule is never proof of end-to-end reachability.
class FirewallCheck final : public QObject
{
  Q_OBJECT
public:
  explicit FirewallCheck(QObject *parent = nullptr);
  void refresh(quint16 corePort, bool visible, bool serving);
  QString status() const
  {
    return m_status;
  }
  QString hint() const
  {
    return m_hint;
  }

Q_SIGNALS:
  void changed();

private:
  friend class FirewallCheckTests;
  using Result = std::function<void(bool, const QString &)>;
  void query(const QString &program, const QStringList &args, Result done);
  void finish(const QString &status, const QString &hint = {});
  void unknown();
  void macCheck();
  void macApps(const QString &gui, const QString &core);
  void linuxCheck();
  void linuxServices();
  void linuxReport(const QString &zone, const QStringList &services);
  QString m_status;
  QString m_hint;
  quint16 m_corePort = 0;
  bool m_visible = false;
  bool m_serving = false;
  QProcess *m_process = nullptr;
  QString m_zone;
  QStringList m_services;
  QStringList m_details;
};
} // namespace deskflow::gui
