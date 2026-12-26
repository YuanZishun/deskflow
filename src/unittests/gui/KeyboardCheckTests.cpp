/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/quick/KeyboardCheck.h"

#include <QSignalSpy>
#include <QTest>

namespace deskflow::gui {

class KeyboardCheckTests : public QObject
{
  Q_OBJECT
  using Access = KeyboardCheck::MacAccess;

  // Supply snapshots instead of querying the permissions of the test process.
  static constexpr Access kGranted{true, true, true, false};

private Q_SLOTS:
  void passiveAccess()
  {
    KeyboardCheck state;
    QSignalSpy changes(&state, &KeyboardCheck::changed);
    const auto idle = state.status();
    state.coreLine("macOS keyboard capture ready");
    state.reset();
    QCOMPARE(changes.size(), 0);

    state.update(true, true, Access{true, false, true, false});
    QVERIFY(state.hint().isEmpty());
    QVERIFY(state.status().contains("界面进程"));
    QVERIFY(!state.status().contains("已建立"));
    const auto before = changes.size();
    state.update(true, true, Access{true, false, true, false});
    QCOMPARE(changes.size(), before);

    state.coreLine("macOS keyboard capture ready");
    QVERIFY(state.status().contains("已建立"));
    QVERIFY(!state.status().contains("未确认"));
    state.update(true, true, Access{false, false, false, true});
    QVERIFY(state.hint().contains("安全输入"));
    state.update(true, true, kGranted);
    QVERIFY(state.hint().isEmpty());
    QVERIFY(state.status().contains("已建立"));

    state.update(true, false, Access{true, true, false, true});
    QVERIFY(state.status().contains("发送权限"));
    QVERIFY(state.hint().isEmpty());
    state.update(true, false, Access{false, true, true, false});
    QVERIFY(state.status().contains("界面进程"));
    state.update(true, false, kGranted);
    QVERIFY(!state.status().contains("界面进程"));
    QVERIFY(!state.status().contains("已提供"));
    state.reset();
    QCOMPARE(state.status(), idle);
  }

  void macCaptureAndLayout()
  {
    KeyboardCheck state;
    state.update(true, true, kGranted);
    state.coreLine("[2026-01-02T03:04:05.678+08:00] WARNING: macOS keyboard capture permission unavailable");
    QVERIFY(state.hint().contains("权限"));
    state.update(true, true, kGranted);
    QVERIFY(!state.hint().isEmpty());
    state.coreLine("INFO: macOS keyboard capture ready");
    QVERIFY(state.hint().isEmpty());
    state.coreLine("macOS keyboard using ASCII fallback layout");
    QVERIFY(state.status().contains("ASCII"));
    QVERIFY(state.hint().isEmpty());

    state.coreLine("WARN: macOS keyboard layout data unavailable");
    QVERIFY(state.hint().contains("布局"));
    state.coreLine("macOS keyboard capture ready");
    QVERIFY(state.hint().contains("布局"));
    state.coreLine("macOS keyboard layout translation failed");
    QVERIFY(state.status().contains("转换失败"));
    state.coreLine("macOS keyboard using ASCII fallback layout");
    QVERIFY(!state.hint().isEmpty());
    state.coreLine("ERROR: macOS keyboard event tap unavailable");
    state.coreLine("macOS keyboard layout translation recovered");
    QVERIFY(state.status().contains("恢复"));
    QVERIFY(state.hint().contains("监听"));
    state.coreLine("macOS keyboard capture ready");
    QVERIFY(state.hint().isEmpty());
  }

  void waylandKeyboardAndKeymap()
  {
    KeyboardCheck state;
    state.update(true, false, std::nullopt);
    const auto initial = state.status();
    state.coreLine("ei: secondary pointer ready");
    state.coreLine("ei: secondary mouse ready");
    QCOMPARE(state.status(), initial);
    state.coreLine("WARNING: ei: secondary keyboard unavailable");
    QVERIFY(state.hint().contains("键盘"));
    const auto problem = state.hint();
    state.coreLine("ei: secondary pointer ready");
    state.coreLine("macOS keyboard capture ready");
    QCOMPARE(state.hint(), problem);

    state.coreLine("INFO: ei: secondary keyboard ready");
    QVERIFY(state.hint().isEmpty());
    state.coreLine("ei: secondary keyboard has no XKB keymap, using default");
    state.coreLine("ei: secondary keyboard ready");
    QVERIFY(state.hint().contains("XKB"));
    state.coreLine("ei: secondary keyboard paused");
    state.coreLine("ei: secondary keyboard XKB keymap restored");
    QVERIFY(!state.hint().contains("XKB"));
    QVERIFY(state.hint().contains("暂停"));
    state.coreLine("ei: secondary keyboard ready");
    QVERIFY(state.hint().isEmpty());
    state.coreLine("ei: secondary keyboard removed");
    QVERIFY(state.hint().contains("移除"));
    state.update(true, true, std::nullopt);
    QVERIFY(state.hint().isEmpty());
    state.coreLine("ei: secondary keyboard unavailable");
    QVERIFY(state.hint().isEmpty());
    state.update(true, false, std::nullopt);
    QCOMPARE(state.status(), initial);
  }

  void fixedEventsOnly()
  {
    KeyboardCheck state;
    state.update(true, false, std::nullopt);
    QSignalSpy changes(&state, &KeyboardCheck::changed);
    state.coreLine("ei: secondary keyboard unavailable");
    QCOMPARE(changes.size(), 1);
    state.coreLine("ei: secondary keyboard unavailable");
    state.coreLine("peer name: ei: secondary keyboard ready");
    state.coreLine("INFO: ei: secondary keyboard ready private-content");
    state.coreLine("ei: secondary keyboard ready\nprivate-content");
    state.coreLine(QString(500, ' ') + "ei: secondary keyboard ready");
    QCOMPARE(changes.size(), 1);
    QVERIFY(!state.hint().isEmpty());
    QVERIFY(!state.status().contains("private-content"));
    QVERIFY(!state.hint().contains("private-content"));
    QVERIFY(!state.status().contains("secondary keyboard"));
    state.reset();
    QVERIFY(state.hint().isEmpty());
    state.coreLine("ei: secondary keyboard unavailable");
    state.reset();
    QCOMPARE(changes.size(), 2);
  }
};

} // namespace deskflow::gui

QTEST_GUILESS_MAIN(deskflow::gui::KeyboardCheckTests)
#include "KeyboardCheckTests.moc"
