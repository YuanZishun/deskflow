/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/Clipboard.h"
#include "deskflow/ClipboardRules.h"
#include "gui/config/ServerConfig.h"
#include "gui/quick/ClipboardPolicy.h"
#include "gui/quick/Transfers.h"
#include "gui/quick/Workspaces.h"

#include <QImage>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace deskflow::clipboard;
using deskflow::gui::ClipboardPolicy;
using deskflow::gui::Workspaces;

class ClipboardPolicyTests : public QObject
{
  Q_OBJECT
  QTemporaryDir m_directory;

private Q_SLOTS:
  void initTestCase()
  {
    QVERIFY(m_directory.isValid());
    qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8());
    qputenv("XDG_STATE_HOME", m_directory.path().toUtf8());
    Settings::setSettingsFile(m_directory.filePath("clipboard.conf"));
    Settings::setStateFile(m_directory.filePath("clipboard.state"));
  }

  void init()
  {
    Settings::proxy().clear();
    Settings::setValue(Settings::Core::ComputerName, "host");
  }

  void directionsAndWorkspace()
  {
    ServerConfig config;
    config.addClient("alpha");
    config.addClient("beta");
    ClipboardPolicy policy(config);
    Workspaces spaces(config);
    const auto home = spaces.currentName();
    QCOMPARE(policy.computers(), QStringList({"alpha", "beta"}));
    QCOMPARE(route({}, "alpha"), kAll);
    auto a = policy.rule("alpha");
    a["direction"] = "receive";
    a["html"] = false;
    QVERIFY(policy.save("alpha", a));
    auto b = policy.rule("beta");
    b["direction"] = "send";
    b["image"] = false;
    QVERIFY(policy.save("beta", b));
    QCOMPARE(route({}, "alpha"), 0U);
    QCOMPARE(route("alpha", {}), kText | kImage);
    QCOMPARE(route({}, "beta"), kText | kHtml);
    QCOMPARE(route("beta", {}), 0U);
    QCOMPARE(route("AlpHa", "BETA"), kText);
    QCOMPARE(route("beta", "alpha"), 0U);

    QVERIFY(spaces.create("Office"));
    a["direction"] = "off";
    QVERIFY(policy.save("alpha", a));
    QCOMPARE(route("alpha", "beta"), 0U);
    QVERIFY(spaces.activate(home));
    QCOMPARE(route("alpha", "beta"), kText);
    QVERIFY(spaces.activate("Office"));
    QCOMPARE(route("alpha", "beta"), 0U);
  }

  void filterMixedFormats()
  {
    using enum IClipboard::Format;
    Clipboard original, filtered;
    QVERIFY(original.open(99));
    QVERIFY(original.empty());
    original.add(Text, "note");
    original.add(HTML, "<b>note</b>");
    original.add(Bitmap, std::string("B\0M", 3));
    original.close();
    QVERIFY(filter(original, kText | kImage, &filtered));
    QVERIFY(filtered.open(0));
    QCOMPARE(filtered.get(Text), "note");
    QCOMPARE(filtered.get(Bitmap), std::string("B\0M", 3));
    QVERIFY(!filtered.has(HTML));
    filtered.close();
    const auto before = original.marshall();
    QVERIFY(!filter(filtered, kHtml, &original));
    QVERIFY(!filter(filtered, 0, &original));
    QCOMPARE(original.marshall(), before);
    QVERIFY(filter(original, kHtml, &filtered));
    QVERIFY(!filter(filtered, kText | kImage));
    QVERIFY(filter(filtered, kHtml));
  }

  void masterAndPause()
  {
    ServerConfig config;
    ClipboardPolicy policy(config);
    QSignalSpy applied(&policy, &ClipboardPolicy::applied);
    policy.setEnabled(false);
    QCOMPARE(route({}, "alpha"), 0U);
    QCOMPARE(route("alpha", {}), 0U);
    policy.setEnabled(true);
    policy.pause(true);
    QVERIFY(policy.paused());
    QVERIFY(ClipboardPolicy(config).paused());
    QCOMPARE(route("beta", "alpha"), 0U);
    const auto remaining = Settings::value(kPauseUntil).toLongLong() - QDateTime::currentMSecsSinceEpoch();
    QVERIFY(remaining > 590000 && remaining <= 600000);
    policy.pause(false);
    QCOMPARE(route("beta", "alpha"), kAll);
    QCOMPARE(applied.count(), 4);
    Settings::setValue(kPauseUntil, QDateTime::currentMSecsSinceEpoch() + 150);
    policy.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(applied.count(), 5, 2000);
    QVERIFY(!policy.paused());
  }

  void invalidRules()
  {
    ServerConfig config;
    config.addClient("alpha");
    ClipboardPolicy policy(config);
    auto a = policy.rule("alpha");
    QVERIFY(!policy.save("host", a));
    QVERIFY(!policy.save("missing", a));
    QVERIFY(!policy.save("alpha", {}));
    a["text"] = "true";
    QVERIFY(!policy.save("alpha", a));
    a["text"] = true;
    a["direction"] = "invalid";
    QVERIFY(!policy.save("alpha", a));
    QVERIFY(!policy.error().isEmpty());
    Settings::setValue(kRules, QVariantMap{{"alpha", a}});
    QCOMPARE(route("alpha", {}), 0U);
    QCOMPARE(route({}, "alpha"), 0U);
    a["direction"] = "both";
    Settings::setValue(Settings::Server::ExternalConfig, true);
    QVERIFY(!policy.save("alpha", a));
    QVERIFY(policy.computers().isEmpty());
  }

  void manualSendNeverForwardsAutomatically()
  {
    ServerConfig config;
    config.addClient("alpha");
    ClipboardPolicy policy(config);
    auto rule = policy.rule("alpha");
    rule["manual"] = true;
    QVERIFY(policy.save("alpha", rule));
    QCOMPARE(route({}, "alpha"), 0U);
    QCOMPARE(route("beta", "alpha"), 0U);
    QCOMPARE(route("alpha", {}), kAll);
    rule["manual"] = "yes";
    QVERIFY(!policy.save("alpha", rule));
  }

  void applicationExclusions()
  {
    ServerConfig config;
    config.addClient("alpha");
    ClipboardPolicy policy(config);
    Workspaces spaces(config);
    const auto home = spaces.currentName();
    auto a = policy.rule("alpha");
    a["excluded"] = QStringList{"secret.exe", "private app.exe"};
    QVERIFY(validRule(a));
    if (policy.sourceSupported())
      QVERIFY(policy.save("alpha", a));
    else {
      QVERIFY(!policy.save("alpha", a));
      // Simulate a workspace restored on a system without OS attribution.
      Settings::setValue(kRules, QVariantMap{{"alpha", a}});
    }
    QVERIFY(requiresSource());
    QCOMPARE(route({}, "alpha", "SECRET.exe"), 0U);
    QCOMPARE(route({}, "alpha", "editor.exe"), kAll);
    QCOMPARE(route({}, "alpha"), 0U);
    QCOMPARE(route("alpha", {}, "editor.exe"), 0U);
    QCOMPARE(route("beta", "alpha", "editor.exe"), 0U);
    QVERIFY(spaces.create("Other"));
    a["excluded"] = QStringList{};
    QVERIFY(policy.save("alpha", a));
    QCOMPARE(route({}, "alpha"), kAll);
    QVERIFY(spaces.activate(home));
    QCOMPARE(route({}, "alpha"), 0U);
    a["excluded"] = QStringList{"folder/not-an-app.exe"};
    QVERIFY(!policy.save("alpha", a));
    a["excluded"] = QVariantList{true};
    QVERIFY(!policy.save("alpha", a));
  }

  void explicitSend()
  {
    ServerConfig config;
    config.addClient("alpha");
    ClipboardPolicy policy(config);
    deskflow::gui::Transfers sender;
    QSignalSpy requests(&sender, &deskflow::gui::Transfers::openChannel);
    QMimeData data;
    data.setText("note");
    data.setHtml("<b>note</b>");
    QImage image(24, 10, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    image.setText("Comment", QString(1024, 'a'));
    data.setImageData(image);
    auto send = [&](const QString &format) { return policy.sendCurrent("alpha", format, "peer", sender, &data); };
    QVERIFY(!send("text"));
    auto a = policy.rule("alpha");
    a["manual"] = true;
    QVERIFY(policy.save("alpha", a));
    QVERIFY(!send("unknown"));
    QVERIFY(send("html"));
    QCOMPARE(sender.title(), "Clipboard.html.txt");
    QCOMPARE(sender.size(), 11);
    QVERIFY(!sender.textMode());
    QVERIFY(!send("text"));
    sender.cancel();
    QVERIFY(send("image"));
    QCOMPARE(sender.title(), "Clipboard.png");
    QVERIFY(sender.size() > 0 && sender.size() < 1024);
    sender.cancel();
    QVERIFY(send("text"));
    QCOMPARE(sender.size(), 4);
    QVERIFY(sender.textMode());
    sender.cancel();
    policy.pause(true);
    QVERIFY(!send("image"));
    policy.pause(false);
    a["image"] = false;
    QVERIFY(policy.save("alpha", a));
    QVERIFY(!send("image"));
    data.setText(QString(65537, 'x'));
    QVERIFY(!send("text"));
    data.setText("note");
    a["excluded"] = QStringList{"secret.exe"};
    Settings::setValue(kRules, QVariantMap{{"alpha", a}});
    QVERIFY(!send("text"));
    QCOMPARE(requests.count(), 3);
  }
};

QTEST_MAIN(ClipboardPolicyTests)
#include "ClipboardPolicyTests.moc"
