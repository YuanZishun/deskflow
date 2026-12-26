/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/EiEmulation.h"

#include <QTest>

class EiEmulationTests : public QObject
{
  Q_OBJECT

  struct Device
  {
    int starts = 0;
    int stops = 0;
    std::uint32_t sequence = 0;
  };

  static void start(Device *device, std::uint32_t sequence)
  {
    ++device->starts;
    device->sequence = sequence;
  }
  static void stop(Device *device)
  {
    ++device->stops;
  }

private Q_SLOTS:
  void lateKeyboard()
  {
    Device pointer, keyboard;
    deskflow::EiEmulation<Device> state;
    QVERIFY(state.resume(&pointer));
    QVERIFY(state.ensure(&pointer, start));
    QVERIFY(!state.ensure(nullptr, start));
    QVERIFY(!state.ensure(&keyboard, start));
    QVERIFY(state.resume(&keyboard));
    QVERIFY(state.ensure(&keyboard, start));
    QVERIFY(keyboard.sequence > pointer.sequence);
    QVERIFY(state.ensure(&pointer, start));
    QCOMPARE(pointer.starts, 1);
    QCOMPARE(keyboard.starts, 1);
    state.stop(stop);
    QCOMPARE(keyboard.stops, 1);
    QCOMPARE(pointer.stops, 1);
  }

  void pausedKeyboardAndActivePointer()
  {
    Device pointer, keyboard;
    deskflow::EiEmulation<Device> state;
    QVERIFY(state.resume(&pointer));
    QVERIFY(state.resume(&keyboard));
    QVERIFY(state.ensure(&pointer, start));
    QVERIFY(state.ensure(&keyboard, start));
    const auto previous = keyboard.sequence;
    QVERIFY(state.suspend(&keyboard));
    QVERIFY(!state.suspend(&keyboard));
    QVERIFY(!state.ensure(&keyboard, start));
    QVERIFY(state.active());
    QVERIFY(state.ensure(&pointer, start));
    QVERIFY(state.resume(&keyboard));
    QVERIFY(state.ensure(&keyboard, start));
    QVERIFY(keyboard.sequence > previous);
    QCOMPARE(pointer.starts, 1);
    QCOMPARE(keyboard.starts, 2);
    state.stop(stop);
    QCOMPARE(keyboard.stops, 1);
    QCOMPARE(pointer.stops, 1);
  }

  void sharedDeviceAndIdleTimeout()
  {
    Device combined;
    deskflow::EiEmulation<Device> state;
    QVERIFY(state.resume(&combined));
    QVERIFY(!state.resume(&combined));
    for (int role = 0; role < 3; ++role)
      QVERIFY(state.ensure(&combined, start));
    QCOMPARE(combined.starts, 1);
    state.stop(stop);
    state.stop(stop);
    QCOMPARE(combined.stops, 1);
    QVERIFY(!state.active());
    QVERIFY(state.ready(&combined));
    QVERIFY(state.ensure(&combined, start));
    QCOMPARE(combined.starts, 2);
    QVERIFY(state.suspend(&combined));
    state.stop(stop);
    QCOMPARE(combined.stops, 1);
    QVERIFY(!state.ready(&combined));
  }

  void replacementAndSessionReset()
  {
    Device old, replacement;
    deskflow::EiEmulation<Device> state;
    QVERIFY(state.resume(&old));
    QVERIFY(state.ensure(&old, start));
    QVERIFY(state.resume(&replacement));
    QVERIFY(state.suspend(&old));
    QVERIFY(!state.active());
    QVERIFY(state.ensure(&replacement, start));
    state.clear();
    QVERIFY(!state.active());
    QVERIFY(!state.ensure(&old, start));
    QVERIFY(!state.ensure(&replacement, start));
    state.stop(stop);
    QCOMPARE(old.stops, 0);
    QCOMPARE(replacement.stops, 0);
  }
};

QTEST_GUILESS_MAIN(EiEmulationTests)
#include "EiEmulationTests.moc"
