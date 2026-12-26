/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#include "base/Log.h"

#include "arch/Arch.h"
#include "platform/OSXKeyState.h"

#include <QTest>

class OSXKeyStateTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  void accessPreflight();
  void readUnavailable();
  void layoutFallback();
  void mappedModifiers();
  void mappedCharacter();
  void quartzFallback();
  void cleanupAfterInterruption();
  void mapModifiersFromOSX_OSXMask();
  void fakePollShift();
  void fakePollChar();
  void fakePollCharWithModifier();

private:
  void nativeRoundTrip(KeyID key, KeyModifierMask mask, CGKeyCode code);
  Arch m_arch;
  Log m_log;
};
