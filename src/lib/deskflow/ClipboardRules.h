/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "common/Settings.h"
#include "deskflow/IClipboard.h"

#include <QDateTime>
#include <QRegularExpression>

namespace deskflow::clipboard {

inline const auto kRules = QStringLiteral("quickClipboardRulesV1");
inline const auto kPauseUntil = QStringLiteral("quickClipboardPauseUntil");
inline constexpr unsigned kText = 1;
inline constexpr unsigned kHtml = 2;
inline constexpr unsigned kImage = 4;
inline constexpr unsigned kAll = kText | kHtml | kImage;

inline bool validRule(const QVariantMap &rule)
{
  static const QStringList directions{"both", "send", "receive", "off"};
  if (rule.size() != 4 + rule.contains("manual") + rule.contains("excluded") ||
      (rule.contains("manual") && rule.value("manual").typeId() != QMetaType::Bool) ||
      !directions.contains(rule.value("direction").toString()))
    return false;
  for (const auto key : {"text", "html", "image"}) {
    if (rule.value(key).typeId() != QMetaType::Bool)
      return false;
  }
  if (rule.contains("excluded")) {
    const auto list = rule.value("excluded");
    if (list.typeId() != QMetaType::QStringList && list.typeId() != QMetaType::QVariantList)
      return false;
    const auto names = list.toList();
    if (names.size() > 32)
      return false;
    static const QRegularExpression valid(
        R"(\A[^<>:"/\\|?*,;\p{C}]{1,250}\.exe\z)", QRegularExpression::CaseInsensitiveOption
    );
    for (const auto &name : names) {
      if (name.typeId() != QMetaType::QString || !valid.match(name.toString()).hasMatch() ||
          name.toString().trimmed() != name.toString())
        return false;
    }
  }
  return true;
}

inline QVariantMap rule(const QString &name)
{
  const auto saved = Settings::value(kRules);
  const auto rules = saved.toMap();
  const auto id = name.toCaseFolded();
  if (!saved.isValid() || (saved.canConvert<QVariantMap>() && !rules.contains(id)))
    return {{"direction", "both"}, {"text", true}, {"html", true}, {"image", true}};
  const auto entry = rules.value(id).toMap();
  if (!validRule(entry))
    return {{"direction", "off"}, {"text", false}, {"html", false}, {"image", false}};
  return entry;
}

inline bool paused()
{
  return Settings::value(kPauseUntil).toLongLong() > QDateTime::currentMSecsSinceEpoch();
}

// Directions are relative to the server. Empty endpoint denotes the primary.
inline bool sourceAllowed(const QVariantMap &settings, const QString &owner)
{
  const auto excluded = settings.value("excluded").toStringList();
  return excluded.isEmpty() || (!owner.isEmpty() && !excluded.contains(owner, Qt::CaseInsensitive));
}

inline bool requiresSource()
{
  const auto rules = Settings::value(kRules).toMap();
  for (const auto &rule : rules) {
    if (!rule.toMap().value("excluded").toStringList().isEmpty())
      return true;
  }
  return false;
}

inline unsigned formats(const QString &name, const QString &direction, const QString &owner = {}, bool manual = false)
{
  if (name.isEmpty())
    return kAll;
  const auto settings = rule(name);
  if (!sourceAllowed(settings, owner) || (direction == "send" && settings.value("manual").toBool() != manual))
    return 0;
  const auto allowed = settings.value("direction").toString();
  if (allowed != "both" && allowed != direction)
    return 0;
  return (settings.value("text").toBool() ? kText : 0) | (settings.value("html").toBool() ? kHtml : 0) |
         (settings.value("image").toBool() ? kImage : 0);
}

inline unsigned route(const QString &source, const QString &destination, const QString &owner = {})
{
  if (paused() || !Settings::value(Settings::Server::EnableClipboard).toBool())
    return 0;
  // Remote clipboard packets carry no authenticated source application.
  return formats(source, QStringLiteral("receive")) &
         formats(destination, QStringLiteral("send"), source.isEmpty() ? owner : QString());
}

// An item with no allowed representations must leave the receiving OS clipboard
// untouched. Passing no destination checks availability without copying content.
inline bool filter(const IClipboard &source, unsigned mask, IClipboard *destination = nullptr)
{
  using enum IClipboard::Format;
  if (!mask || !source.open(source.getTime()))
    return false;
  bool any = false;
  const auto copy = [&](IClipboard::Format format, unsigned bit) {
    if (!(mask & bit) || !source.has(format))
      return;
    if (destination) {
      if (!any) {
        if (!destination->open(source.getTime()))
          return;
        if (!destination->empty()) {
          destination->close();
          return;
        }
      }
      destination->add(format, source.get(format));
    }
    any = true;
  };
  copy(Text, kText);
  copy(HTML, kHtml);
  copy(Bitmap, kImage);
  source.close();
  if (destination && any)
    destination->close();
  return any;
}

} // namespace deskflow::clipboard
