/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ClipboardPolicy.h"

#include "Transfers.h"
#include "deskflow/ClipboardRules.h"
#include "deskflow/ClipboardSource.h"
#include "gui/config/ServerConfig.h"

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>

namespace deskflow::gui {

namespace {
QByteArray encode(const QMimeData &data, const QString &format, qint64 limit)
{
  if (format == "text" || format == "html") {
    if (!data.hasFormat(format == "text" ? "text/plain" : "text/html"))
      return {};
    const auto value = format == "text" ? data.text() : data.html();
    if (value.size() > limit)
      return {};
    return value.toUtf8();
  }
  if (format != "image" || !data.hasImage())
    return {};

  const auto image = qvariant_cast<QImage>(data.imageData());
  if (image.isNull() || qint64(image.width()) * image.height() > 16 * 1024 * 1024)
    return {};
  // Export pixels alone, without clipboard MIME sidecars, EXIF or text metadata.
  const auto pixels = image.convertToFormat(QImage::Format_RGBA8888);
  if (pixels.isNull())
    return {};
  const QImage clean(pixels.constBits(), pixels.width(), pixels.height(), pixels.bytesPerLine(), pixels.format());
  QBuffer output;
  if (!output.open(QIODevice::WriteOnly) || !clean.save(&output, "PNG"))
    return {};
  return output.data();
}
} // namespace

ClipboardPolicy::ClipboardPolicy(ServerConfig &config) : m_config(config)
{
  m_timer.setSingleShot(true);
  m_timer.setTimerType(Qt::PreciseTimer);
  connect(&m_timer, &QTimer::timeout, this, [this] {
    refresh();
    if (!paused())
      Q_EMIT applied();
  });
  refresh();
}

bool ClipboardPolicy::enabled() const
{
  return Settings::value(Settings::Server::EnableClipboard).toBool();
}

void ClipboardPolicy::setEnabled(bool enabled)
{
  if (enabled != this->enabled())
    write(Settings::Server::EnableClipboard, enabled);
}

bool ClipboardPolicy::paused() const
{
  return clipboard::paused();
}

bool ClipboardPolicy::sourceSupported() const
{
  return clipboard::Source::supported;
}

bool ClipboardPolicy::sendCurrent(
    const QString &name, const QString &format, const QString &host, Transfers &transfers, const QMimeData *provided
)
{
  const auto mask = format == "text"    ? clipboard::kText
                    : format == "html"  ? clipboard::kHtml
                    : format == "image" ? clipboard::kImage
                                        : 0;
  const auto canSend = [&] {
    return !host.isEmpty() && !transfers.active() && computers().contains(name) && enabled() && !paused() &&
           rule(name).value("manual").toBool() && mask && rule(name).value(format).toBool() &&
           (rule(name).value("direction") == "send" || rule(name).value("direction") == "both");
  };
  if (!canSend())
    return fail(tr("当前规则不允许投送所选格式，或另有投送正在进行。"));

  const auto source = !provided && !rule(name).value("excluded").toStringList().isEmpty() ? clipboard::Source::capture()
                                                                                          : clipboard::Source{};
  if (!clipboard::sourceAllowed(rule(name), source.owner()))
    return fail(tr("复制来源被排除或无法确认，已拦截此次投送。"));
  const auto maxBytes = format == "text" ? 65536 : 16 * 1024 * 1024;
  const auto limit = qBound(0, Settings::value(Settings::Server::ClipboardSize).toInt(), 16) * 1024 * 1024;
  if (!limit)
    return fail(tr("当前剪贴板大小上限为零，无法发送。"));
  const auto *data = provided ? provided : QGuiApplication::clipboard()->mimeData();
  auto bytes = data ? encode(*data, format, qMin(limit, maxBytes)) : QByteArray{};
  if (bytes.isEmpty() || bytes.size() > qMin(limit, maxBytes))
    return fail(
        tr("剪贴板没有此格式或内容过大。此次上限 %1 KiB，图片最多 16777216 像素。").arg(qMin(limit, maxBytes) / 1024)
    );

  // Delayed clipboard rendering can run a nested event loop. Recheck the
  // owner and all editable rules before handing the bytes to the transport.
  if (!canSend() || !(clipboard::formats(name, "send", source.owner(), true) & mask))
    return fail(tr("来源或规则已变化，已拦截此次投送。"));
  m_error.clear();
  if (format == "text")
    transfers.sendText(host, QString::fromUtf8(bytes));
  else
    transfers.sendClipboardFile(host, format, std::move(bytes));
  if (!transfers.active())
    return fail(transfers.error());
  Q_EMIT changed();
  return true;
}

void ClipboardPolicy::pause(bool paused)
{
  if (paused != this->paused())
    write(clipboard::kPauseUntil, QDateTime::currentMSecsSinceEpoch() + (paused ? 600000 : 0));
}

void ClipboardPolicy::refresh()
{
  m_timer.stop();
  const auto deadline = Settings::value(clipboard::kPauseUntil).toLongLong();
  const auto now = QDateTime::currentMSecsSinceEpoch();
  if (deadline > now)
    m_timer.start(static_cast<int>(qMin<qint64>(600000, deadline - now)));
  Q_EMIT changed();
}

QStringList ClipboardPolicy::computers() const
{
  QStringList result;
  if (!m_config.useExternalConfig()) {
    for (const auto &computer : m_config.computers()) {
      if (!computer.isNull() && !computer.isServer())
        result.append(computer.name());
    }
  }
  return result;
}

QVariantMap ClipboardPolicy::rule(const QString &name) const
{
  return clipboard::rule(name);
}

bool ClipboardPolicy::save(const QString &name, const QVariantMap &rule)
{
  if (!computers().contains(name) || !clipboard::validRule(rule))
    return fail(tr("设备或剪贴板规则无效。"));
  const auto excluded = rule.value("excluded").toStringList();
  if (!sourceSupported() && !excluded.isEmpty() && excluded != this->rule(name).value("excluded").toStringList())
    return fail(tr("当前系统无法可靠识别复制来源，不能新增应用排除项。"));
  auto rules = Settings::value(clipboard::kRules).toMap();
  rules.insert(name.toCaseFolded(), rule);
  return write(clipboard::kRules, rules);
}

bool ClipboardPolicy::fail(const QString &message)
{
  m_error = message;
  Q_EMIT changed();
  return false;
}

bool ClipboardPolicy::write(const QString &key, const QVariant &value)
{
  if (m_config.useExternalConfig() || !Settings::isWritable())
    return fail(tr("请使用可写的内置配置后再修改剪贴板规则。"));
  m_error.clear();
  auto &store = Settings::proxy().get();
  const auto previous = store.value(key);
  if (previous == value) {
    refresh();
    return true;
  }
  store.setValue(key, value);
  store.sync();
  if (store.status() != QSettings::NoError) {
    if (previous.isValid())
      store.setValue(key, previous);
    else
      store.remove(key);
    store.sync();
    return fail(tr("剪贴板规则保存失败，请检查配置文件权限。"));
  }
  refresh();
  Q_EMIT applied();
  return true;
}

} // namespace deskflow::gui
