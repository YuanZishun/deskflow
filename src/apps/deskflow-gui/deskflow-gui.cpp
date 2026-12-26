/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2024 Chris Rizzitello <sithord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2024 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/Constants.h"
#include "common/ExitCodes.h"
#include "common/I18N.h"
#include "common/PlatformInfo.h"
#include "common/UrlConstants.h"
#include "common/VersionInfo.h"
#include "gui/Diagnostic.h"
#include "gui/MainWindow.h"
#include "gui/Messages.h"
#include "gui/StyleUtils.h"
#ifdef DESKFLOW_QUICK_UI
#include "gui/quick/QuickWindow.h"
#include <QTemporaryDir>
#ifdef Q_OS_MACOS
#include "gui/quick/MacQuickProfile.h"
#endif
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QLocalSocket>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QSharedMemory>

#if defined(Q_OS_MACOS)
#include "gui/OSXHelpers.h"
#endif

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
#include "platform/XDGPortalRegistry.h"
#endif

using namespace deskflow::gui;

int main(int argc, char *argv[])
{
  // Do not show ICC messages
#if defined(Q_OS_UNIX) && defined(QT_DEBUG)
  // Fixes Fedora bug where qDebug() messages aren't printed.
  QLoggingCategory::setFilterRules(QStringLiteral("*.debug=true\nqt.*=false"));
#else
  QLoggingCategory::setFilterRules(QStringLiteral("qt.gui.icc=false"));
#endif

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
  if (QT_VERSION < QT_VERSION_CHECK(6, 10, 0))
    deskflow::platform::setAppId();
#endif

  QCoreApplication::setApplicationName(kAppName);
  QCoreApplication::setOrganizationName(kAppName);
  QCoreApplication::setApplicationVersion(kVersion);
  QCoreApplication::setOrganizationDomain(kOrgDomain); // used in prefix, can't be a url
  QGuiApplication::setDesktopFileName(kRevFqdnName);

  QApplication app(argc, argv);

  // Add Command Line Options
  auto helpOption = QCommandLineOption({"h", "help"}, "Display Help on the command line");
  auto versionOption = QCommandLineOption({"v", "version"}, "Display version information");
  auto resetOption = QCommandLineOption("reset", "Reset all settings");

  QCommandLineParser parser;
  parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
  parser.addOption(helpOption);
  parser.addOption(versionOption);
  parser.addOption(resetOption);
#ifdef DESKFLOW_QUICK_UI
  const QCommandLineOption quickOption("quick", "Open the Qt Quick interface");
  parser.addOption(quickOption);
#ifdef Q_OS_MACOS
  const QCommandLineOption widgetsOption("widgets", "Open the classic interface (default: Qt Quick)");
  parser.addOption(widgetsOption);
#endif
#ifndef Q_OS_WIN
  const QCommandLineOption smokeOption(
      "quick-smoke-test", "Check packaged Quick pages and exit without starting sharing"
  );
  parser.addOption(smokeOption);
#endif
#endif
  parser.parse(QCoreApplication::arguments());
  bool quick = false;
#if defined(DESKFLOW_QUICK_UI) && defined(Q_OS_MACOS)
  if (parser.isSet(quickOption) && parser.isSet(widgetsOption)) {
    qCritical("Choose either --quick or --widgets.");
    return s_exitArgs;
  }
  quick = !parser.isSet(widgetsOption);
#elif defined(DESKFLOW_QUICK_UI)
  quick = parser.isSet(quickOption);
#endif

  const auto *displayName = quick ? "DeskLink" : kAppName;
  const auto header = QStringLiteral("%1: %2\n").arg(displayName, kDisplayVersion);
  if (quick) {
    QGuiApplication::setApplicationDisplayName(QString::fromLatin1(displayName));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/deskflow/qml/icons/desklink.svg")));
  }

  if (!parser.errorText().isEmpty()) {
    qCritical().noquote() << parser.errorText() << "\nUse --help for more information.";
    return s_exitArgs;
  }

#if defined(DESKFLOW_QUICK_UI) && !defined(Q_OS_WIN)
  if (parser.isSet(smokeOption)) {
    // Packaging checks must never activate a running GUI, open a listener,
    // request input access or create keys in the user's profile.
    QTemporaryDir profile;
    if (!profile.isValid() || !qputenv("XDG_CONFIG_HOME", profile.path().toUtf8()) ||
        !qputenv("XDG_STATE_HOME", profile.path().toUtf8()))
      return EXIT_FAILURE;
    return checkQuickPackage();
  }
#endif

  if (parser.isSet(helpOption)) {
    QTextStream(stdout) << header << QStringLiteral("  %1\n\n").arg(kAppDescription)
                        << parser.helpText().replace(QApplication::applicationFilePath(), kAppId);
    return s_exitSuccess;
  }

  if (parser.isSet(versionOption)) {
    QTextStream(stdout) << header << kCopyright << Qt::endl;
    return s_exitSuccess;
  }

#if defined(DESKFLOW_QUICK_UI) && defined(Q_OS_MACOS)
  // Set the profile before I18N first reads Settings. The core inherits it.
  if (!configureMacQuickProfile(app.applicationDirPath())) {
    QMessageBox::critical(nullptr, displayName, QObject::tr("Could not open the DeskLink profile."));
    return EXIT_FAILURE;
  }
#endif
  QTextStream(stdout) << "initial language: " << I18N::currentLanguage() << '\n';

  const auto shmId = QStringLiteral("%1-gui").arg(kAppId);
  // Create a shared memory segment with a unique key
  // This is to prevent a new instance from running if one is already running
  QSharedMemory sharedMemory(shmId);

  // Attempt to attach first and detach in order to clean up stale shm chunks
  // This can happen if the previous instance was killed or crashed
  if (sharedMemory.attach())
    sharedMemory.detach();

  // If we can create 1 byte of SHM we are the only instance
  if (!sharedMemory.create(1)) {
    // Ping the running instance to have it show itself
    QLocalSocket socket;
    socket.connectToServer(shmId, QLocalSocket::ReadOnly);
    if (!socket.waitForConnected()) {
      // If we can't connect to the other instance tell the user its running.
      // This should never happen but just incase we should show something
      QMessageBox::information(nullptr, displayName, QObject::tr("%1 is already running").arg(kAppName));
    }
    socket.disconnectFromServer();
    return s_exitDuplicate;
  }

  if (!deskflow::platform::isMac() && qEnvironmentVariable("XDG_CURRENT_DESKTOP") != QLatin1String("KDE")) {
    QApplication::setStyle("fusion");
  }

  // Sets the fallback icon path and fallback theme
  updateIconTheme();

  if (!quick)
    qInstallMessageHandler(deskflow::gui::messages::messageHandler);
  qInfo("%s v%s", displayName, kDisplayVersion);

#if defined(Q_OS_MACOS)

  if (app.applicationDirPath().startsWith("/Volumes/")) {
    QString msgBody = QStringLiteral(
        "Please drag %1 to the Applications folder, "
        "and open it from there."
    );
    QMessageBox::information(nullptr, displayName, msgBody.arg(displayName));
    return 1;
  }

  // Quick can display diagnostics and pair before accessibility permission is granted.
  if (!quick && !checkMacAssistiveDevices()) {
    return 1;
  }
#endif

  // --no-reset
  if (parser.isSet(resetOption)) {
    diagnostic::clearSettings(false);
  }

#ifdef DESKFLOW_QUICK_UI
  if (quick)
    return runQuickWindow(app, shmId);
#endif

  MainWindow mainWindow;
  mainWindow.open();

  return QApplication::exec();
}
