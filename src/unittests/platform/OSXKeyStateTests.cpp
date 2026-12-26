/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2011 Nick Bolton
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXKeyStateTests.h"

#include "base/EventQueue.h"
#include "base/ILogOutputter.h"

#include <QLineEdit>
#include <QScopeGuard>

namespace {
// A synthetic UC table for each layout, independent of the user's input source.
class LayoutKeys final : public OSXKeyState
{
public:
  explicit LayoutKeys(IEventQueue *queue) : OSXKeyState(queue, {"en"}, false)
  {
  }
  bool missing = false;
  bool shortData = false;
  bool preferAscii = false;
  bool asciiAvailable = true;
  mutable int asciiRequests = 0;

  Layout copyLayout(bool ascii) const override
  {
    if (ascii)
      ++asciiRequests;
    Layout result;
    if (ascii ? !asciiAvailable : missing)
      return result;
    struct Table
    {
      UCKeyboardLayout layout;
      alignas(4) UCKeyModifiersToTableNum modifiers;
      alignas(4) UCKeyToCharTableIndex index;
      alignas(4) UCKeyOutput keys[128];
    } table{};
    table.layout.keyLayoutHeaderFormat = kUCKeyLayoutHeaderFormat;
    table.layout.keyLayoutDataVersion = 0x0100;
    table.layout.keyboardTypeCount = 1;
    table.layout.keyboardTypeList[0].keyModifiersToTableNumOffset = offsetof(Table, modifiers);
    table.layout.keyboardTypeList[0].keyToCharTableIndexOffset = offsetof(Table, index);
    table.modifiers.keyModifiersToTableNumFormat = kUCKeyModifiersToTableNumFormat;
    table.modifiers.modifiersCount = 1;
    table.index.keyToCharTableIndexFormat = kUCKeyToCharTableIndexFormat;
    table.index.keyToCharTableSize = 128;
    table.index.keyToCharTableCount = 1;
    table.index.keyToCharTableOffsets[0] = offsetof(Table, keys);
    table.keys[kVK_ANSI_A] = ascii ? 'a' : 'q';
    result.preferAscii = !ascii && preferAscii;
    result.data.reset(CFDataCreate(
        kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(&table), !ascii && shortData ? 1 : sizeof(table)
    ));
    return result;
  }
};

class LayoutLog final : public ILogOutputter
{
public:
  int fallbacks = 0;
  int unavailable = 0;
  int recovered = 0;
  void open(const QString &) override
  {
  }
  void close() override
  {
  }
  bool write(LogLevel::Level, const QString &message) override
  {
    if (message.contains("macOS keyboard using ASCII fallback layout"))
      ++fallbacks;
    if (message.contains("macOS keyboard layout data unavailable"))
      ++unavailable;
    if (message.contains("macOS keyboard layout translation recovered"))
      ++recovered;
    return false;
  }
};

// Capture the final HID/Quartz output without posting to the active desktop.
// Keep the production KeyMap, KeyState, modifier logic and payload construction.
class RecordingKeys final : public OSXKeyState
{
public:
  explicit RecordingKeys(IEventQueue *queue) : OSXKeyState(queue, {"en"}, false)
  {
    updateKeyMap();
  }
  struct Event
  {
    uint32_t type;
    uint32_t code;
    uint64_t flags;
  };
  QList<Event> hid;
  QList<Event> quartz;
  bool denyPost = false;
  bool omitRead = false;
  KeyButtonSet held;

  bool pressed(KeyButton button) const
  {
    KeyButtonSet result;
    pollPressedKeys(result);
    return result.contains(button);
  }

protected:
  void readKeys(::KeyMap &keys) const override
  {
    if (omitRead)
      return;
    auto *bits = reinterpret_cast<uint8_t *>(keys);
    for (const auto key : held)
      bits[(key - 1) / 8] |= 1u << ((key - 1) % 8);
  }

  kern_return_t postHIDEvent(uint32_t type, const NXEventData &event, uint32_t flags) override
  {
    const auto code = event.key.keyCode;
    hid.append({type, code, flags});
    if (denyPost)
      return kIOReturnNotPermitted;
    if (type == NX_KEYDOWN || (type == NX_FLAGSCHANGED && (flags & kCGEventFlagMaskShift)))
      held.insert(code + 1);
    else
      held.erase(code + 1);
    return KERN_SUCCESS;
  }

  void postCGEvent(CGEventRef event) override
  {
    quartz.append(
        {CGEventGetType(event), static_cast<uint32_t>(CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode)),
         CGEventGetFlags(event)}
    );
  }
};
} // namespace

void OSXKeyStateTests::initTestCase()
{
  m_arch.init();
  m_log.setFilter(LogLevel::Level::Warning);
}

void OSXKeyStateTests::mapModifiersFromOSX_OSXMask()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);

  KeyModifierMask outMask = 0;

  uint32_t shiftMask = 0 | kCGEventFlagMaskShift;
  outMask = keyState.mapModifiersFromOSX(shiftMask);
  QCOMPARE(outMask, KeyModifierShift);

  uint32_t ctrlMask = 0 | kCGEventFlagMaskControl;
  outMask = keyState.mapModifiersFromOSX(ctrlMask);
  QCOMPARE(outMask, KeyModifierControl);

  uint32_t altMask = 0 | kCGEventFlagMaskAlternate;
  outMask = keyState.mapModifiersFromOSX(altMask);
  QCOMPARE(outMask, KeyModifierAlt);

  uint32_t cmdMask = 0 | kCGEventFlagMaskCommand;
  outMask = keyState.mapModifiersFromOSX(cmdMask);
  QCOMPARE(outMask, KeyModifierSuper);

  uint32_t capsMask = 0 | kCGEventFlagMaskAlphaShift;
  outMask = keyState.mapModifiersFromOSX(capsMask);
  QCOMPARE(outMask, KeyModifierCapsLock);

  uint32_t numMask = 0 | kCGEventFlagMaskNumericPad;
  outMask = keyState.mapModifiersFromOSX(numMask);
  QCOMPARE(outMask, KeyModifierNumLock);
}

void OSXKeyStateTests::accessPreflight()
{
  qInfo(
      "AX trusted=%d, CG post=%d, CG listen=%d, HID post=%d (0 granted, 1 denied, 2 unknown)", AXIsProcessTrusted(),
      CGPreflightPostEventAccess(), CGPreflightListenEventAccess(), IOHIDCheckAccess(kIOHIDRequestTypePostEvent)
  );
}

void OSXKeyStateTests::readUnavailable()
{
  EventQueue queue;
  RecordingKeys keys(&queue);
  keys.omitRead = true;
  IKeyState::KeyButtonSet pressed;
  keys.pollPressedKeys(pressed);
  QVERIFY(pressed.empty());
  keys.omitRead = false;
  keys.held = {1, 8, 9, 57, 61, 128};
  keys.pollPressedKeys(pressed);
  QVERIFY(pressed == keys.held);
}

void OSXKeyStateTests::layoutFallback()
{
  EventQueue queue;
  LayoutKeys state(&queue);
  LayoutLog log;
  const auto level = m_log.getFilter();
  m_log.insert(&log);
  m_log.setFilter(LogLevel::Level::Info);
  const auto reset = qScopeGuard([&] {
    m_log.remove(&log);
    m_log.setFilter(level);
  });

  // This event is never posted to Quartz or any application.
  const auto event = CGEventCreate(nullptr);
  QVERIFY(event);
  const auto release = qScopeGuard([event] { CFRelease(event); });
  CGEventSetType(event, kCGEventKeyDown);
  CGEventSetFlags(event, 0);
  CGEventSetIntegerValueField(event, kCGKeyboardEventKeycode, kVK_ANSI_A);
  OSXKeyState::KeyIDs ids;
  KeyModifierMask mask = 0;
  const auto map = [&] { return state.mapKeyFromEvent(ids, &mask, event); };
  QVERIFY(!state.mapKeyFromEvent(ids, nullptr, nullptr));
  const auto button = map();
  QVERIFY(button);
  QVERIFY(ids == OSXKeyState::KeyIDs{'q'});
  QCOMPARE(state.asciiRequests, 0);

  state.missing = true;
  QCOMPARE(map(), button);
  QVERIFY(ids == OSXKeyState::KeyIDs{'a'});
  state.missing = false;
  state.shortData = true;
  QCOMPARE(state.mapKeyFromEvent(ids, nullptr, event), button);
  QVERIFY(ids == OSXKeyState::KeyIDs{'a'});
  state.shortData = false;
  state.preferAscii = true;
  QCOMPARE(map(), button);
  QVERIFY(ids == OSXKeyState::KeyIDs{'a'});
  QCOMPARE(log.fallbacks, 1);

  state.asciiAvailable = false;
  QCOMPARE(map(), button);
  QVERIFY(ids == OSXKeyState::KeyIDs{'q'});
  state.missing = true;
  QVERIFY(!map());
  QVERIFY(!map());
  QVERIFY(ids.empty());
  QCOMPARE(log.unavailable, 1);
  CGEventSetType(event, kCGEventKeyUp);
  QCOMPARE(map(), button);
  CGEventSetType(event, kCGEventKeyDown);
  CGEventSetIntegerValueField(event, kCGKeyboardEventKeycode, kVK_RightArrow);
  QVERIFY(map());
  QVERIFY(ids == OSXKeyState::KeyIDs{kKeyRight});
  QCOMPARE(log.recovered, 0);
  state.missing = false;
  state.preferAscii = false;
  CGEventSetIntegerValueField(event, kCGKeyboardEventKeycode, kVK_ANSI_A);
  QCOMPARE(map(), button);
  QCOMPARE(map(), button);
  QCOMPARE(log.recovered, 1);
}

void OSXKeyStateTests::mappedModifiers()
{
  EventQueue queue;
  RecordingKeys keys(&queue);
  const auto checkShift = [&](KeyID id, CGKeyCode code, unsigned side) {
    keys.fakeKeyDown(id, 0, 1, "en");
    QVERIFY(keys.pressed(code + 1));
    QVERIFY(keys.isKeyDown(code + 1));
    QCOMPARE(keys.hid.last().type, NX_FLAGSCHANGED);
    QCOMPARE(keys.hid.last().code, code);
    QCOMPARE(keys.hid.last().flags, kCGEventFlagMaskShift | side);
    QVERIFY(keys.fakeKeyUp(1));
    QVERIFY(!keys.pressed(code + 1));
    QCOMPARE(keys.hid.last().type, NX_FLAGSCHANGED);
    QCOMPARE(keys.hid.last().code, code);
    QCOMPARE(keys.hid.last().flags, 0u);
  };
  checkShift(kKeyShift_L, kVK_Shift, NX_DEVICELSHIFTKEYMASK);
  checkShift(kKeyShift_R, kVK_RightShift, NX_DEVICERSHIFTKEYMASK);
  QCOMPARE(keys.hid.size(), 4);
  QVERIFY(keys.quartz.empty());
}

void OSXKeyStateTests::mappedCharacter()
{
  EventQueue queue;
  RecordingKeys keys(&queue);
  uint32_t code = 0, mask = 0;
  QVERIFY(keys.mapDeskflowHotKeyToMac('a', 0, code, mask));
  for (const auto modifiers : {KeyModifierMask(0), KeyModifierMask(KeyModifierShift)}) {
    keys.fakeKeyDown('a', modifiers, 1, "en");
    QVERIFY(keys.pressed(code + 1));
    QCOMPARE(keys.hid.last().type, NX_KEYDOWN);
    QCOMPARE(keys.hid.last().code, code);
    QVERIFY(keys.fakeKeyUp(1));
    QCOMPARE(keys.hid.last().type, NX_KEYUP);
    QCOMPARE(keys.hid.last().code, code);
    QVERIFY(!keys.pressed(code + 1));
  }
  QVERIFY(keys.quartz.empty());
}

void OSXKeyStateTests::quartzFallback()
{
  EventQueue queue;
  RecordingKeys keys(&queue);
  keys.denyPost = true;
  keys.fakeKeyDown(kKeyShift_L, 0, 1, "en");
  keys.fakeKeyDown('A', KeyModifierShift, 2, "en");
  QVERIFY(keys.fakeKeyUp(2));
  QVERIFY(keys.fakeKeyUp(1));
  QCOMPARE(keys.quartz.size(), 4);
  QCOMPARE(keys.quartz.at(0).code, kVK_Shift);
  QCOMPARE(keys.quartz.at(1).type, kCGEventKeyDown);
  QCOMPARE(keys.quartz.at(1).code, keys.hid.at(1).code);
  QVERIFY(keys.quartz.at(1).flags & kCGEventFlagMaskShift);
  QCOMPARE(keys.quartz.at(2).type, kCGEventKeyUp);
  QCOMPARE(keys.quartz.at(3).flags, 0u);
  QVERIFY(keys.held.empty());
}

void OSXKeyStateTests::cleanupAfterInterruption()
{
  EventQueue queue;
  RecordingKeys keys(&queue);
  keys.fakeKeyDown(kKeyShift_R, 0, 1, "en");
  keys.fakeKeyDown('A', KeyModifierShift, 2, "en");
  QVERIFY(!keys.held.empty());
  keys.fakeAllKeysUp();
  QVERIFY(keys.held.empty());
  QVERIFY(!keys.fakeKeyUp(1));
  QVERIFY(!keys.fakeKeyUp(2));
  QCOMPARE(keys.getModifierStateAsOSXFlags(), 0u);
}

// Only run live tests in a dedicated, interactive desktop session. Capturing
// the focused window is unsafe in unattended CI, even if the process is trusted.
void OSXKeyStateTests::nativeRoundTrip(KeyID key, KeyModifierMask mask, CGKeyCode code)
{
  if (qEnvironmentVariable("DESKFLOW_TEST_NATIVE_KEYS") != "1")
    QSKIP("Real keyboard injection is opt-in. Set DESKFLOW_TEST_NATIVE_KEYS=1 on a dedicated macOS test desktop.");
  if (!AXIsProcessTrusted() || !CGPreflightPostEventAccess() ||
      IOHIDCheckAccess(kIOHIDRequestTypePostEvent) != kIOHIDAccessTypeGranted)
    QSKIP("macOS does not authorize this test process to post keyboard events.");
  if (QGuiApplication::platformName() != "cocoa")
    QSKIP("A focused Cocoa window is required for live keyboard tests.");

  EventQueue queue;
  OSXKeyState keys(&queue, {"en"}, false);
  keys.updateKeyMap();
  QLineEdit target;
  target.setWindowTitle("Deskflow keyboard test");
  target.show();
  target.activateWindow();
  target.setFocus();
  QTRY_VERIFY_WITH_TIMEOUT(target.isActiveWindow() && target.hasFocus(), 2000);
  const auto pressed = [&] {
    IKeyState::KeyButtonSet result;
    keys.pollPressedKeys(result);
    return result.contains(code + 1);
  };
  QVERIFY(!pressed());
  const auto release = qScopeGuard([&] { keys.fakeAllKeysUp(); });
  keys.fakeKeyDown(key, mask, 1, "en");
  QTRY_VERIFY_WITH_TIMEOUT(pressed(), 1000);
  QVERIFY(keys.fakeKeyUp(1));
  QTRY_VERIFY_WITH_TIMEOUT(!pressed(), 1000);
}

void OSXKeyStateTests::fakePollShift()
{
  nativeRoundTrip(kKeyShift_L, 0, kVK_Shift);
  if (!QTest::currentTestResolved())
    nativeRoundTrip(kKeyShift_R, 0, kVK_RightShift);
}

void OSXKeyStateTests::fakePollChar()
{
  nativeRoundTrip('a', 0, kVK_ANSI_A);
}

void OSXKeyStateTests::fakePollCharWithModifier()
{
  nativeRoundTrip('a', KeyModifierShift, kVK_ANSI_A);
}

QTEST_MAIN(OSXKeyStateTests)
