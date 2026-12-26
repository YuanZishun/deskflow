/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "QuickWindow.h"

#include "QuickController.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QQmlApplicationEngine>
#include <QSystemTrayIcon>
#include <QWindow>

namespace deskflow::gui {

QWindow *loadQuickWindow(QQmlApplicationEngine &engine, QuickController &controller, bool visible)
{
  engine.setInitialProperties({{"backend", QVariant::fromValue(&controller)}, {"visible", visible}});
  engine.load(QUrl(QStringLiteral("qrc:/deskflow/qml/Main.qml")));
  return engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QWindow *>(engine.rootObjects().first());
}

int checkQuickPackage()
{
  const QFileInfo core(QDir(QCoreApplication::applicationDirPath()), kCoreBinName);
  if (!core.isFile() || !core.isExecutable()) {
    qCritical() << "Missing executable:" << core.filePath();
    return EXIT_FAILURE;
  }
  QuickController controller;
  bool warnings = false;
  QQmlApplicationEngine engine;
  QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings] { warnings = true; });
  auto *window = loadQuickWindow(engine, controller, false);
  if (!window)
    return EXIT_FAILURE;
  for (const auto *page :
       {"discover", "devices", "layout", "spaces", "keys", "clipboard", "send", "diagnostics", "settings"}) {
    if (!window->setProperty("page", page))
      return EXIT_FAILURE;
    QCoreApplication::processEvents();
    if (warnings || controller.running() || window->isVisible())
      return EXIT_FAILURE;
  }
  QTextStream(stdout) << "Deskflow Quick ready" << Qt::endl;
  return EXIT_SUCCESS;
}

int runQuickWindow(QApplication &app, const QString &socketName)
{
  QuickController controller;
  QQmlApplicationEngine engine;
  auto *window = loadQuickWindow(engine, controller);
  if (!window) {
#ifdef Q_OS_MACOS
    qCritical("Failed to load the Quick window. Restart with --widgets for the classic interface.");
#else
    qCritical("Failed to load the Quick window. Restart without --quick for the classic interface.");
#endif
    return EXIT_FAILURE;
  }

  const auto showWindow = [window] {
    if (window->windowState() == Qt::WindowMinimized)
      window->showNormal();
    window->show();
    window->raise();
    window->requestActivate();
  };
  QMenu menu;
  QSystemTrayIcon tray(QIcon(QStringLiteral(":/deskflow/qml/icons/desklink.svg")));
  if (QSystemTrayIcon::isSystemTrayAvailable()) {
    auto *status = menu.addAction(QString());
    status->setEnabled(false);
    menu.addAction(QObject::tr("打开 DeskLink"), window, showWindow);
    auto *targets = menu.addMenu(QObject::tr("切换控制"));
    QObject::connect(targets, &QMenu::aboutToShow, &controller, [targets, &controller] {
      targets->clear();
      QStringList names = controller.clients();
      names.prepend(controller.localName());
      for (const auto &name : names) {
        auto *action = targets->addAction(name, &controller, [&controller, name] { controller.switchControl(name); });
        action->setCheckable(true);
        action->setChecked(name == controller.controlTarget());
        action->setEnabled(!action->isChecked());
      }
    });
    menu.addAction(QObject::tr("识别屏幕"), &controller, &QuickController::identify);
    auto *clipboard = menu.addAction(QObject::tr("共享剪贴板"));
    clipboard->setCheckable(true);
    QObject::connect(clipboard, &QAction::triggered, &controller, [&controller](bool checked) {
      controller.clipboard()->setProperty("enabled", checked);
    });
    auto *stop = menu.addAction(QObject::tr("停止共享"), &controller, &QuickController::stop);
    menu.addSeparator();
    menu.addAction(QObject::tr("退出"), &app, &QApplication::quit);
    QObject::connect(&menu, &QMenu::aboutToShow, &controller, [&controller, status, stop, targets, clipboard] {
      status->setText(
          controller.controlTarget().isEmpty() ? controller.status()
                                               : QObject::tr("正在控制 %1").arg(controller.controlTarget())
      );
      stop->setEnabled(controller.running());
      targets->setEnabled(controller.canSwitchControl());
      clipboard->setEnabled(!controller.running() || controller.server());
      clipboard->setChecked(controller.clipboard()->property("enabled").toBool());
    });
    QObject::connect(
        &tray, &QSystemTrayIcon::activated, window, [showWindow](QSystemTrayIcon::ActivationReason reason) {
          if (reason == QSystemTrayIcon::Trigger)
            showWindow();
        }
    );
    tray.setContextMenu(&menu);
    tray.show();
  }
  QLocalServer activation;
  QLocalServer::removeServer(socketName);
  QObject::connect(&activation, &QLocalServer::newConnection, window, [&activation, showWindow] {
    while (auto *socket = activation.nextPendingConnection())
      socket->deleteLater();
    showWindow();
  });
  if (!activation.listen(socketName))
    qWarning() << activation.errorString();

  QObject::connect(&app, &QApplication::aboutToQuit, &controller, &QuickController::shutdown);
  controller.initialize();
  return QApplication::exec();
}

} // namespace deskflow::gui
