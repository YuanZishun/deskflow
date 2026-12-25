/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "Workspaces.h"

#include "common/Settings.h"
#include "deskflow/ClipboardRules.h"
#include "gui/config/ServerConfig.h"

#include <QCryptographicHash>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScreen>
#include <QSet>
#include <optional>

namespace deskflow::gui {
namespace {

// Store inactive workspaces as one top-level value. ServerConfig::commit replaces
// internalConfig, and the Widgets editor removes unknown groups. Keeping this in
// the same INI lets QSettings atomically sync the active data and the index.
const QString kStorage = QStringLiteral("quickWorkspacesV1");
const QString kLocal = QStringLiteral("localName");
const QString kTop = QStringLiteral("internalConfig/rightEdge/top");
const QString kBottom = QStringLiteral("internalConfig/rightEdge/bottom");
const QString kPercent = QStringLiteral("internalConfig/rightEdge/percent");
const QString kScreens = QStringLiteral("internalConfig/screens/size");
const QString kScreen = QStringLiteral("internalConfig/screens/%1/name");

bool allowed(const QString &key)
{
  // The profile never supplies security, identity, process, hook or file settings.
  static const QRegularExpression computer(QStringLiteral(
      R"(\Acomputer_[a-zA-Z0-9_.-]{1,255}/(?:name|aliases|halfDuplex(?:Caps|Num|Scroll)Lock|)"
      R"(modifier(?:Alt|AltGr|Ctrl|Meta|Shift|Super)|switchCorner(?:Size|TopLeft|TopRight|BottomLeft|)"
      R"(BottomRight)|weakX11Focus|xtestIsXineramaUnaware)\z)"
  ));
  return key == Settings::Client::RemoteHost || key == Settings::Server::EnableClipboard || key == clipboard::kRules ||
         key == Settings::Server::GridWidth || key == Settings::Server::GridHeight ||
         key.startsWith("internalConfig/screens/") || key.startsWith("internalConfig/hotkeys/") || key == kTop ||
         key == kBottom || key == kPercent || computer.match(key).hasMatch();
}

QVariantMap capture(QSettings &store)
{
  QVariantMap values;
  const auto keys = store.allKeys();
  for (const auto &key : keys) {
    if (allowed(key))
      values.insert(key, store.value(key));
  }
  return values;
}

void replace(QSettings &store, const QVariantMap &oldValues, const QVariantMap &newValues)
{
  for (auto it = oldValues.cbegin(); it != oldValues.cend(); ++it) {
    if (!newValues.contains(it.key()))
      store.remove(it.key());
  }
  for (auto it = newValues.cbegin(); it != newValues.cend(); ++it)
    store.setValue(it.key(), it.value());
}

// The computer identity is global. Rewrite references in an inactive profile
// if the user has since renamed this computer, never the global name itself.
bool updateLocalName(QVariantMap &values, const QString &local)
{
  const auto old = values.take(kLocal).toString();
  if (old == local)
    return true;
  if (old.isEmpty() || local.isEmpty() || values.contains(Settings::Computer::Name.arg(local)))
    return false;

  const auto prefix = QStringLiteral("computer_%1/").arg(old);
  const auto replacement = QStringLiteral("computer_%1/").arg(local);
  const auto keys = values.keys();
  for (const auto &key : keys) {
    if (key.startsWith(prefix)) {
      const auto value = values.take(key);
      values.insert(replacement + key.mid(prefix.size()), key.endsWith("/name") ? QVariant(local) : value);
    } else if (
        (key.endsWith("/name") || key.endsWith("/switchScreenName") || key.endsWith("/typeScreenName")) &&
        values.value(key).toString() == old
    ) {
      values.insert(key, local);
    }
  }
  return true;
}

// Check bounds before ServerConfig reads array lengths and indexes its grid.
bool valid(const QVariantMap &values, const QString &local)
{
  const auto width = values.value(Settings::Server::GridWidth, kServerGridWidth).toInt();
  const auto height = values.value(Settings::Server::GridHeight, kServerGridHeight).toInt();
  if (width < 1 || width > 64 || height < 1 || height > 64 || values.value(kScreens).toInt() != width * height)
    return false;

  QSet<QString> names;
  for (int i = 1; i <= width * height; ++i) {
    const auto name = values.value(kScreen.arg(i)).toString();
    if (name.isEmpty())
      continue;
    if (names.contains(name.toCaseFolded()) || values.value(Settings::Computer::Name.arg(name)).toString() != name)
      return false;
    names.insert(name.toCaseFolded());
  }
  if (!names.isEmpty() &&
      (!names.contains(local.toCaseFolded()) || values.value(Settings::Computer::Name.arg(local)).toString() != local))
    return false;

  for (auto it = values.cbegin(); it != values.cend(); ++it) {
    const auto &key = it.key();
    if (!allowed(key))
      return false;
    if (key.endsWith("/size") || key.endsWith("/type") || key.endsWith("/switchInDirection") ||
        key.endsWith("/lockCursorToScreen")) {
      bool ok;
      const int count = it.value().toInt(&ok);
      const int max = key.endsWith("/size")                ? 4096
                      : key.endsWith("/type")              ? static_cast<int>(Action::Type::mousebutton)
                      : key.endsWith("/switchInDirection") ? static_cast<int>(Action::SwitchDirection::down)
                                                           : static_cast<int>(Action::LockCursorMode::off);
      if (!ok || count < 0 || count > max || (key.endsWith("/size") && count > values.size()))
        return false;
    }
  }
  return true;
}

QVariantMap summary(const QString &name, int count, bool split, bool clipboard, bool active)
{
  return {
      {"name", name}, {"count", qMax(0, count - 1)}, {"split", split}, {"clipboard", clipboard}, {"active", active}
  };
}

} // namespace

Workspaces::Workspaces(ServerConfig &config) : m_config(config)
{
  const auto data = Settings::value(kStorage);
  const auto state = data.toMap();
  m_current = state.value("current", tr("我的工位")).toString();
  m_saved = state.value("saved").toMap();
  m_bindings = state.value("screens").toMap();
  m_automatic = state.value("automatic").toBool();
  m_invalid = data.isValid() && (!state.contains("current") || !state.value("saved").canConvert<QVariantMap>() ||
                                 m_current.isEmpty() || m_saved.contains(m_current));
}

void Workspaces::monitorScreens()
{
  const auto scan = [this] {
    QStringList ids;
    bool stable = true;
    for (auto *screen : QGuiApplication::screens()) {
      const auto serial = screen->serialNumber().trimmed();
      const auto model = screen->model().trimmed();
      const bool unique = !serial.isEmpty() && serial != "0" && serial != "unknown";
      if (!unique && model.isEmpty())
        return updateScreens({}, false);
      stable &= unique;
      ids.append(screen->manufacturer() + QChar(0) + model + QChar(0) + (unique ? serial : QString()));
    }
    updateScreens(ids, stable);
  };
  m_screenTimer.setSingleShot(true);
  connect(&m_screenTimer, &QTimer::timeout, this, scan);
  const auto schedule = [this] { m_screenTimer.start(1200); };
  connect(qGuiApp, &QGuiApplication::screenAdded, this, schedule);
  connect(qGuiApp, &QGuiApplication::screenRemoved, this, schedule);
  scan();
}

void Workspaces::updateScreens(QStringList ids, bool reliable)
{
  ids.sort();
  QString digest;
  if (!ids.isEmpty() && !ids.contains(QString())) {
    const auto data = QJsonDocument::fromVariant(ids).toJson(QJsonDocument::Compact);
    digest = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
  }
  if (digest == m_environment)
    return;
  m_environment = digest;
  m_reliable = reliable && environmentAvailable() && !ids.removeDuplicates();
  const auto match = matchedName();
  if (m_automatic && m_reliable && !match.isEmpty() && match != m_current && readOnlyReason().isEmpty() &&
      activate(match))
    return;
  refresh();
}

bool Workspaces::bindEnvironment(bool bind)
{
  if (!environmentAvailable())
    return fail(tr("无法识别当前显示器组合。"));
  if (!matchedName().isEmpty() && matchedName() != m_current)
    return fail(tr("请先在原工作空间解除关联。"));
  QScopedValueRollback rollback(m_bindings);
  if (bind)
    m_bindings.insert(m_environment, m_current);
  else
    m_bindings.remove(m_environment);
  if (!save(m_current, m_saved, false))
    return false;
  rollback.commit();
  return true;
}

bool Workspaces::setAutomatic(bool automatic)
{
  QScopedValueRollback rollback(m_automatic, automatic);
  if (!save(m_current, m_saved, false))
    return false;
  rollback.commit();
  return true;
}

void Workspaces::setRunning(bool running)
{
  if (m_running != running) {
    m_running = running;
    refresh();
  }
}

void Workspaces::refresh()
{
  Q_EMIT changed();
}

QString Workspaces::readOnlyReason() const
{
  if (m_invalid)
    return tr("无法读取工作空间记录，已保留原配置。");
  if (m_running)
    return tr("请先停止键鼠共享，再切换或编辑工作空间。");
  if (m_config.useExternalConfig())
    return tr("正在使用外部配置文件，无法切换或编辑工作空间。");
  if (!Settings::isWritable())
    return tr("配置文件只读，无法保存工作空间。");
  return {};
}

QVariantList Workspaces::entries() const
{
  QVariantList result{summary(
      m_current, m_config.numComputers(), !m_config.rightEdge().top.isEmpty(),
      Settings::value(Settings::Server::EnableClipboard).toBool(), true
  )};
  for (auto it = m_saved.cbegin(); it != m_saved.cend(); ++it) {
    const auto data = it.value().toMap();
    int count = 0;
    for (auto item = data.cbegin(); item != data.cend(); ++item) {
      if (item.key().startsWith("internalConfig/screens/") && item.key().endsWith("/name") &&
          !item.value().toString().isEmpty())
        ++count;
    }
    result.append(summary(
        it.key(), count, !data.value(kTop).toString().isEmpty(),
        data.value(Settings::Server::EnableClipboard, true).toBool(), false
    ));
  }
  return result;
}

bool Workspaces::validNewName(const QString &name, const QString &except) const
{
  if (name.isEmpty() || name.size() > 40 || name.simplified() != name)
    return false;
  auto names = m_saved.keys();
  names.append(m_current);
  names.removeAll(except);
  return !names.contains(name, Qt::CaseInsensitive);
}

bool Workspaces::fail(const QString &reason)
{
  m_error = reason;
  Q_EMIT errorChanged();
  return false;
}

bool Workspaces::create(const QString &name)
{
  const auto clean = name.simplified();
  if (!validNewName(clean))
    return fail(tr("请输入不重复的工作空间名称，最多 40 个字符。"));
  return save(clean, m_saved, true);
}

bool Workspaces::rename(const QString &name, const QString &newName)
{
  const auto clean = newName.simplified();
  if (!validNewName(clean, name))
    return fail(tr("请输入不重复的工作空间名称，最多 40 个字符。"));
  if (name != m_current && !m_saved.contains(name))
    return fail(tr("找不到此工作空间。"));
  auto saved = m_saved;
  if (name != m_current)
    saved.insert(clean, saved.take(name));
  QScopedValueRollback rollback(m_bindings);
  for (auto &bound : m_bindings) {
    if (bound.toString() == name)
      bound = clean;
  }
  if (!save(name == m_current ? clean : m_current, saved, false))
    return false;
  rollback.commit();
  return true;
}

bool Workspaces::remove(const QString &name)
{
  auto saved = m_saved;
  if (!saved.remove(name))
    return fail(tr("仅可删除非当前工作空间。"));
  return save(m_current, saved, false);
}

bool Workspaces::activate(const QString &name)
{
  if (!m_saved.contains(name))
    return fail(tr("请选择其他工作空间。"));
  return save(name, m_saved, true);
}

bool Workspaces::save(const QString &current, QVariantMap saved, bool switching)
{
  if (const auto reason = readOnlyReason(); !reason.isEmpty())
    return fail(reason);
  auto &store = Settings::proxy().get();
  const auto prior = store.value(kStorage);
  const bool restoring = switching && saved.contains(current);
  auto target = restoring ? saved.take(current).toMap() : QVariantMap{};
  const auto local = m_config.getServerName();
  const auto invalid = tr("工作空间的设备名或排列无效，已保留当前配置。");
  if (restoring && (!updateLocalName(target, local) || !valid(target, local)))
    return fail(invalid);

  QVariantMap previous;
  std::optional<ServerConfig> candidate;
  if (switching) {
    // Existing editors own hotkey and computer serialization. Flush pending
    // in-memory edits before taking the snapshot; keep security state global.
    if (m_config != ServerConfig() || !store.contains(kScreens))
      m_config.commit();
    previous = capture(store);
    if (!valid(previous, local))
      return fail(invalid);
    auto snapshot = previous;
    snapshot.insert(kLocal, local);
    saved.insert(m_current, snapshot);
  }
  if (restoring) {
    replace(store, previous, target);
    candidate.emplace();
    const auto edge = candidate->rightEdge();
    if (edge.top != target.value(kTop).toString() || edge.bottom != target.value(kBottom).toString() ||
        edge.percent != target.value(kPercent).toInt()) {
      replace(store, target, previous);
      return fail(invalid);
    }
  }
  auto bindings = m_bindings;
  bindings.removeIf([&](auto iter) {
    const auto name = iter.value().toString();
    return name != current && !saved.contains(name);
  });
  store.setValue(
      kStorage, QVariantMap{{"current", current}, {"saved", saved}, {"screens", bindings}, {"automatic", m_automatic}}
  );
  store.sync();
  if (store.status() != QSettings::NoError) {
    if (restoring)
      replace(store, target, previous);
    if (prior.isValid())
      store.setValue(kStorage, prior);
    else
      store.remove(kStorage);
    store.sync();
    return fail(tr("无法写入工作空间，请检查配置文件权限和可用空间。"));
  }
  if (candidate)
    m_config = std::move(*candidate);
  m_current = current;
  m_saved = std::move(saved);
  m_bindings = std::move(bindings);
  m_error.clear();
  Q_EMIT errorChanged();
  refresh();
  if (switching)
    Q_EMIT applied();
  return true;
}

} // namespace deskflow::gui
