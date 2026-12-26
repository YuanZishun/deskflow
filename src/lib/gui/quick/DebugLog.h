/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>

namespace deskflow::gui {

class DebugLog final : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
  Q_PROPERTY(int capacity READ capacity CONSTANT)

public:
  explicit DebugLog(QObject *parent = nullptr);
  QVariantList entries() const
  {
    return m_entries;
  }
  int capacity() const
  {
    return 300;
  }

  // Only call append with application-authored summaries. Never pass input
  // data, socket payloads, raw exceptions or identifiers from other devices.
  void append(const QString &category, const QString &message, const QString &level = QStringLiteral("info"));
  void coreLine(const QString &line);
  Q_INVOKABLE void clear();
  Q_INVOKABLE bool copy(const QString &category, bool problemsOnly);

private:
  friend class DebugLogTests;
  QString report(const QString &category, bool problemsOnly) const;

  QVariantList m_entries;
  QTimer m_update;
  QElapsedTimer m_interval;
  QSet<QString> m_recent;

Q_SIGNALS:
  void changed();
};

} // namespace deskflow::gui
