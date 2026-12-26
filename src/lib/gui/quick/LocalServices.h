/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QHostAddress>
#include <QNetworkInterface>
#include <QObject>

namespace deskflow::gui {

// DNS-SD is only a source of untrusted candidates. Never advertise a code,
// certificate or permanent identifier. Use the same nonce as UDP discovery.
class LocalServices final : public QObject
{
  Q_OBJECT

public:
  explicit LocalServices(const QByteArray &id, const QList<QNetworkInterface> &links);
  bool start(const QString &name, quint16 port);
  void refresh();

Q_SIGNALS:
  void found(const QByteArray &id, const QString &name, const QHostAddress &host, quint16 port, uint index);
  void removed(const QByteArray &id, uint index);

private:
  const QByteArray m_id;
  const QList<QNetworkInterface> m_links;
  QObject *m_search = nullptr;
};

} // namespace deskflow::gui
