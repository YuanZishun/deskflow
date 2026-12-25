/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

class QApplication;
class QQmlApplicationEngine;
class QWindow;

namespace deskflow::gui {
class QuickController;

QWindow *loadQuickWindow(QQmlApplicationEngine &engine, QuickController &controller, bool visible = true);
int checkQuickPackage();
int runQuickWindow(QApplication &app, const QString &socketName);
} // namespace deskflow::gui
