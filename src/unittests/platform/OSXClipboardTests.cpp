/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2011 Nick Bolton
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXClipboardTests.h"

#include "platform/OSXClipboard.h"
#include "platform/OSXClipboardUTF8Converter.h"

void OSXClipboardTests::open()
{
  OSXClipboard clipboard(kPasteboardUniqueName);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());
  QVERIFY(!clipboard.has(IClipboard::Format::Text));
  clipboard.close();
}

void OSXClipboardTests::singleFormat()
{
  using enum IClipboard::Format;

  OSXClipboard clipboard(kPasteboardUniqueName);
  QVERIFY(clipboard.open(1));
  QVERIFY(clipboard.empty());
  clipboard.add(Text, m_testString);
  QVERIFY(clipboard.has(Text));
  OSXClipboard other(kPasteboardUniqueName);
  QVERIFY(other.open(1));
  QVERIFY(other.empty());
  other.add(Text, "isolated");
  QCOMPARE(other.get(Text), "isolated");
  QCOMPARE(clipboard.get(Text), m_testString);
  QVERIFY(clipboard.empty());
  QVERIFY(!clipboard.has(Text));
  QCOMPARE(other.get(Text), "isolated");
  other.close();
  clipboard.close();
}

void OSXClipboardTests::formatConvert_UTF8()
{
  OSXClipboardUTF8Converter converter;
  QCOMPARE(IClipboard::Format::Text, converter.getFormat());
  QCOMPARE(converter.getOSXFormat(), CFSTR("public.utf8-plain-text"));
  QCOMPARE(converter.fromIClipboard("test data\n"), "test data\r");
  QCOMPARE(converter.toIClipboard("test data\r"), "test data\n");
}

QTEST_MAIN(OSXClipboardTests)
