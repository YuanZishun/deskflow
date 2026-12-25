/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "Shortcuts.h"

#include "common/Settings.h"
#include "gui/config/ServerConfig.h"

#include <QRegularExpression>

namespace deskflow::gui {
namespace {

// Everything written to the core is built from KeySequence and Action. No free-form
// action, option, modifier or computer list is appended to the text configuration.
const QMap<QString, int> kCommands = {
    {"next", Qt::Key_PageDown},
    {"back", Qt::Key_PageUp},
    {"refresh", Qt::Key_F5},
    {"play", Qt::Key_Space},
    {"mute", Qt::Key_VolumeMute}
};

QString keyName(int key)
{
  KeySequence value;
  value.appendKey(key, 0);
  return value.toString();
}

const QList<int> &baseKeys()
{
  static const auto keys = [] {
    QList<int> result;
    for (int i = Qt::Key_0; i <= Qt::Key_9; ++i)
      result << i;
    for (int i = Qt::Key_A; i <= Qt::Key_Z; ++i)
      result << i;
    result << Qt::Key_Left << Qt::Key_Up << Qt::Key_Right << Qt::Key_Down << Qt::Key_Space << Qt::Key_PageUp
           << Qt::Key_PageDown;
    for (int i = Qt::Key_F1; i <= Qt::Key_F12; ++i)
      result << i;
    return result;
  }();
  return keys;
}

KeySequence trigger(const QString &combo)
{
  auto parts = combo.split('+');
  if (parts.size() < 2 || parts.size() > 4)
    return {};
  const QString base = parts.takeLast();
  KeySequence result;
  if (parts.removeOne("Control"))
    result.appendKey(Qt::Key_Control, Qt::ControlModifier);
  if (parts.removeOne("Alt"))
    result.appendKey(Qt::Key_Alt, Qt::AltModifier);
  if (parts.removeOne("Shift"))
    result.appendKey(Qt::Key_Shift, Qt::ShiftModifier);
  if (parts.removeOne("Super"))
    result.appendKey(Qt::Key_Super_L, 0);
  if (!parts.isEmpty())
    return {};
  for (int key : baseKeys()) {
    if (keyName(key) == base) {
      result.appendKey(key, 0);
      return result;
    }
  }
  return {};
}

QString actionName(const Hotkey &key)
{
  if (key.actions().size() != 1 || !trigger(key.keySequence().toString()).valid())
    return {};
  const auto &action = key.actions().first();
  if (action.activeOnRelease())
    return {};
  if (action.type() == static_cast<int>(Action::Type::switchToComputer))
    return "switch";
  if (action.type() == static_cast<int>(Action::Type::keystroke) && action.haveComputers() &&
      action.typeComputerNames().size() == 1) {
    for (const auto &[name, value] : kCommands.asKeyValueRange()) {
      if (keyName(value) == action.keySequence().toString())
        return name;
    }
  }
  return {};
}

bool conflict(const KeySequence &a, const KeySequence &b)
{
  if (a.isMouseButton() || b.isMouseButton())
    return false;
  auto left = a.toString().toLower().split('+');
  auto right = b.toString().toLower().split('+');
  left.sort();
  right.sort();
  return left == right;
}

} // namespace

Shortcuts::Shortcuts(ServerConfig &config) : m_config(config)
{
}

void Shortcuts::refresh()
{
  m_error.clear();
  Q_EMIT errorChanged();
  Q_EMIT changed();
}

QString Shortcuts::readOnlyReason() const
{
  if (m_config.useExternalConfig())
    return tr("请在当前外部配置文件中编辑快捷键。");
  if (!Settings::isWritable())
    return tr("配置文件只读，无法保存快捷操作。");
  return {};
}

QStringList Shortcuts::devices() const
{
  QStringList result;
  static const QRegularExpression safeName(R"(\A[a-zA-Z0-9_.-]{1,255}\z)");
  for (const auto &computer : std::as_const(m_config).computers()) {
    if (!computer.isServer() && safeName.match(computer.name()).hasMatch())
      result.append(computer.name());
  }
  result.sort(Qt::CaseInsensitive);
  return result;
}

QStringList Shortcuts::bases() const
{
  QStringList result;
  for (int key : baseKeys())
    result << keyName(key);
  return result;
}

QVariantList Shortcuts::rows() const
{
  QVariantList result;
  for (const auto &key : std::as_const(m_config).hotkeys()) {
    const auto name = actionName(key);
    QString target;
    if (name == "switch")
      target = key.actions().first().switchComputerName();
    else if (!name.isEmpty())
      target = key.actions().first().typeComputerNames().first();
    result.append(QVariantMap{{"action", name}, {"target", target}, {"combo", key.keySequence().toString()}});
  }
  return result;
}

QString Shortcuts::capture(int key, int modifiers) const
{
  if (!baseKeys().contains(key))
    return {};
  QStringList parts;
#if defined(Q_OS_MACOS)
  // Qt swaps Control/Meta on macOS. The core's Carbon hotkey registration maps
  // Alt to Command and Super to Option, independently of its forwarded keys.
  if (modifiers & Qt::MetaModifier)
    parts << "Control";
  if (modifiers & Qt::ControlModifier)
    parts << "Alt";
  if (modifiers & Qt::AltModifier)
    parts << "Super";
#else
  if (modifiers & Qt::ControlModifier)
    parts << "Control";
  if (modifiers & Qt::AltModifier)
    parts << "Alt";
  if (modifiers & Qt::MetaModifier)
    parts << "Super";
#endif
  if (modifiers & Qt::ShiftModifier)
    parts << "Shift";
  parts << keyName(key);
  return trigger(parts.join('+')).toString();
}

bool Shortcuts::saveShortcut(int index, const QString &combo, const QString &action, const QString &target)
{
  const auto sequence = trigger(combo);
  if (!sequence.valid())
    return fail(tr("请选择一至三个修饰键和一个主键。"));

  auto list = std::as_const(m_config).hotkeys();
  if (index < -1 || index >= list.size() || (index >= 0 && actionName(list.at(index)).isEmpty()))
    return fail(tr("请在经典界面中编辑此快捷键。"));
  for (int i = 0; i < list.size(); ++i) {
    if (i != index && conflict(sequence, list.at(i).keySequence()))
      return fail(tr("这个组合已被使用，请选择其他快捷键。"));
  }

  const bool local = target == m_config.getServerName() && m_config.computerExists(target);
  if (!devices().contains(target) && !(local && action == "switch"))
    return fail(tr("请选择已登记的目标电脑。"));

  Action command;
  command.setRestartServer(false);
  if (action == "switch") {
    command.setType(static_cast<int>(Action::Type::switchToComputer));
    command.setSwitchComputerName(target);
  } else if (kCommands.contains(action)) {
    command.setType(static_cast<int>(Action::Type::keystroke));
    KeySequence stroke;
    stroke.appendKey(kCommands.value(action), 0);
    command.setKeySequence(stroke);
    command.setHaveComputers(true);
    command.addComputer(target);
  } else {
    return fail(tr("不支持此操作。"));
  }

  Hotkey hotkey;
  hotkey.setKeySequence(sequence);
  hotkey.addAction(command);
  if (index == -1)
    list.append(hotkey);
  else
    list.replace(index, hotkey);

  ServerConfig candidate = m_config;
  candidate.setHotkeys(list);
  return save(candidate);
}

bool Shortcuts::removeShortcut(int index)
{
  auto list = std::as_const(m_config).hotkeys();
  if (index < 0 || index >= list.size() || actionName(list.at(index)).isEmpty())
    return fail(tr("请在经典界面中删除此快捷键。"));
  list.removeAt(index);
  ServerConfig candidate = m_config;
  candidate.setHotkeys(list);
  return save(candidate);
}

QStringList Shortcuts::mapping(const QString &target) const
{
  for (const auto &computer : std::as_const(m_config).computers()) {
    if (computer.name() != target || computer.isNull() || computer.isServer())
      continue;
    QStringList result;
    for (auto key : {KeyboardModifier::Super, KeyboardModifier::Ctrl, KeyboardModifier::Alt})
      result.append(valueToKeyboardModifierOption(computer.modifier(static_cast<int>(key))));
    return result;
  }
  return {};
}

bool Shortcuts::setMapping(const QString &target, const QStringList &keys)
{
  if (!devices().contains(target) || keys.size() != 3)
    return fail(tr("请选择目标设备及三个映射键。"));
  ServerConfig candidate = m_config;
  if (!candidate.mapModifiers(
          target, keyboardModifierFromString(keys.at(0)), keyboardModifierFromString(keys.at(1)),
          keyboardModifierFromString(keys.at(2))
      ))
    return fail(tr("不支持此键位映射。"));
  return save(candidate);
}

bool Shortcuts::save(const ServerConfig &candidate)
{
  if (const auto reason = readOnlyReason(); !reason.isEmpty())
    return fail(reason);
  const bool modified = !(candidate == m_config);
  if (modified && !m_config.apply(candidate))
    return fail(tr("写入配置失败，请检查文件权限。"));
  refresh();
  if (modified)
    Q_EMIT applied();
  return true;
}

bool Shortcuts::fail(const QString &error)
{
  m_error = error;
  Q_EMIT errorChanged();
  return false;
}

} // namespace deskflow::gui
