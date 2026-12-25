/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "arch/Arch.h"
#include "common/Settings.h"
#include "gui/quick/ScreenLayoutModel.h"
#include "server/Config.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sstream>

using deskflow::gui::ScreenLayoutModel;
using deskflow::server::Config;
using deskflow::server::ServerConfigReadException;
using enum Direction;

static std::string serialized(const ServerConfig &layout)
{
  QString text;
  QTextStream stream(&text);
  stream << layout;
  return text.toStdString();
}

static QQuickItem *findItem(QQuickItem *root, const QString &name)
{
  if (root->objectName() == name)
    return root;
  for (auto *child : root->childItems()) {
    if (auto *match = findItem(child, name))
      return match;
  }
  return nullptr;
}

class ScreenLayoutTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase()
  {
#if defined(Q_OS_WIN)
    m_arch.init();
#endif
    QVERIFY(m_directory.isValid());
    qputenv("XDG_CONFIG_HOME", m_directory.path().toUtf8());
    qputenv("XDG_STATE_HOME", m_directory.path().toUtf8());
    Settings::setSettingsFile(m_directory.filePath("test.conf"));
    Settings::setStateFile(m_directory.filePath("test.state"));
  }

  void init()
  {
    Settings::proxy().clear();
    Settings::setValue(Settings::Core::ComputerName, "local");
  }

  void grid()
  {
    ServerConfig layout;
    layout.addClient("alpha");
    layout.addClient("beta");
    ScreenLayoutModel model(layout);
    QSignalSpy applied(&model, &ScreenLayoutModel::applied);
    QCOMPARE(model.directions(), QStringList({"beta", "alpha", "", ""}));
    QVERIFY(model.moveScreen(1, 0));
    QVERIFY(model.moveScreen(0, 2));
    QVERIFY(model.moveScreen(1, 3));
    QCOMPARE(applied.count(), 3);
    const ServerConfig restored;
    QCOMPARE(restored.gridNeighbors(), QStringList({"", "", "alpha", "beta"}));
    Config core(nullptr);
    std::istringstream input(serialized(restored));
    input >> core;
    QCOMPARE(core.getNeighbor("local", Top, 0.12f, nullptr), "alpha");
    QCOMPARE(core.getNeighbor("local", Bottom, 0.54f, nullptr), "beta");
    QCOMPARE(core.getNeighbor("beta", Top, 0.21f, nullptr), "local");
  }

  void createServerInSmallGrid()
  {
    Settings::setValue(Settings::Server::GridWidth, 3);
    Settings::setValue(Settings::Server::GridHeight, 3);
    ServerConfig layout;
    QVERIFY(layout.ensureServer());
    QVERIFY(layout.ensureServer());
    QCOMPARE(layout.numComputers(), 1);
    layout.addClient("alpha");
    layout.addClient("beta");
    layout.addClient("gamma");
    QCOMPARE(layout.gridNeighbors(), QStringList({"beta", "alpha", "gamma", ""}));
  }

  void splitAndReturn()
  {
    ServerConfig layout;
    layout.addClient("alpha");
    layout.addClient("beta");
    layout.addClient("gamma");
    layout.addClient("delta");
    ScreenLayoutModel model(layout);
    QVERIFY(model.setEdge("alpha", "gamma", 55));
    const ServerConfig restored;
    QCOMPARE(restored.rightEdge().top, "alpha");
    QCOMPARE(restored.rightEdge().bottom, "gamma");
    QCOMPARE(restored.rightEdge().percent, 55);

    Config core(nullptr);
    std::istringstream input(serialized(restored));
    input >> core;
    QCOMPARE(core.getNeighbor("local", Left, 0.5f, nullptr), "beta");
    QCOMPARE(core.getNeighbor("local", Bottom, 0.5f, nullptr), "delta");
    QVERIFY(core.getNeighbor("local", Top, 0.5f, nullptr).empty());
    QVERIFY(core.getNeighbor("gamma", Bottom, 0.5f, nullptr).empty());
    for (int i = 0; i < 100; ++i) {
      const float position = i / 100.f;
      float landing = -1;
      const auto target = core.getNeighbor("local", Right, position, &landing);
      QCOMPARE(target, i < 55 ? "alpha" : "gamma");
      QVERIFY(qAbs(landing - (i < 55 ? i / 55.f : (i - 55) / 45.f)) < 1e-6f);
      float back = -1;
      QCOMPARE(core.getNeighbor(target, Left, landing, &back), "local");
      QVERIFY(qAbs(position - back) < 1e-6f);
    }

    QVERIFY(model.setEdge("gamma", "alpha", 85));
    QVERIFY(model.setEdge("", "", 0));
    QVERIFY(ServerConfig().rightEdge().top.isEmpty());
    Config unsplit(nullptr);
    std::istringstream grid(serialized(layout));
    grid >> unsplit;
    QCOMPARE(unsplit.getNeighbor("local", Right, 0.99f, nullptr), "gamma");
    QCOMPARE(unsplit.getNeighbor("local", Top, 0.99f, nullptr), "alpha");
  }

  void singleScreenMargins()
  {
    ServerConfig layout;
    layout.addClient("alpha");
    ScreenLayoutModel model(layout);
    QVERIFY(model.setEdge("alpha", "", 20));
    Config core(nullptr);
    std::istringstream input(serialized(ServerConfig()));
    input >> core;
    QVERIFY(core.getNeighbor("local", Right, 0.199f, nullptr).empty());
    QVERIFY(core.getNeighbor("local", Right, 0.8f, nullptr).empty());
    float pos = -1;
    QCOMPARE(core.getNeighbor("local", Right, 0.2f, &pos), "alpha");
    QCOMPARE(pos, 0.f);
    QCOMPARE(core.getNeighbor("alpha", Left, 0.5f, &pos), "local");
    QCOMPARE(pos, 0.5f);
  }

  void refuseInvalidEdits()
  {
    ServerConfig layout;
    layout.addClient("alpha");
    layout.addClient("beta");
    ScreenLayoutModel model(layout);
    QVERIFY(model.setEdge("beta", "alpha", 15));
    const auto original = serialized(layout);
    QSignalSpy applied(&model, &ScreenLayoutModel::applied);
    QVERIFY(!model.setEdge("alpha", "alpha", 50));
    QVERIFY(!model.setEdge("beta", "unknown", 55));
    QVERIFY(!model.setEdge("beta", "alpha", 14));
    QVERIFY(!model.setEdge("beta", "alpha", 86));
    QVERIFY(!model.setEdge("beta", "", 41));
    QVERIFY(!model.setEdge("", "alpha", 0));
    QVERIFY(!model.moveScreen(0, 4));
    QVERIFY(!model.moveScreen(3, 0));
    QVERIFY(!model.moveScreen(-1, 0));

    Settings::setValue(Settings::Server::ExternalConfig, true);
    QVERIFY(!model.readOnlyReason().isEmpty());
    QVERIFY(!model.moveScreen(0, 1));
    QVERIFY(!model.setEdge("", "", 0));
    QCOMPARE(applied.count(), 0);
    QCOMPARE(serialized(layout), original);
    QCOMPARE(serialized(ServerConfig()), original);
  }

  void rejectOverlap()
  {
    ServerConfig layout;
    layout.addClient("alpha");
    layout.addClient("beta");
    layout.commit();
    std::istringstream input("section: links\nlocal:\nright(0,60) = alpha\nright(55,100) = beta\nend\n");
    Config core(nullptr);
    QVERIFY_THROWS_EXCEPTION(ServerConfigReadException, input >> core);
  }

  void keepComplexGrids()
  {
    ServerConfig layout;
    for (int i = 0; i < 5; ++i)
      layout.addClient(QStringLiteral("node%1").arg(i));

    ScreenLayoutModel model(layout);
    const auto initial = serialized(layout);
    QVERIFY(!model.readOnlyReason().isEmpty());
    QVERIFY(!model.moveScreen(0, 1));
    QVERIFY(!model.setEdge("node0", "node1", 50));
    QCOMPARE(serialized(layout), initial);
  }

  void quickEditor()
  {
    ServerConfig layout;
    layout.addClient("alpha");
    layout.addClient("beta");
    ScreenLayoutModel model(layout);
    const QVariantMap backend{
        {"layout", QVariant::fromValue(&model)},
        {"localName", "local"},
        {"server", true},
        {"status", "ready"},
        {"running", false}
    };
    QQmlEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    QQmlComponent component(&engine, QUrl("qrc:/deskflow/qml/ScreenLayout.qml"));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQuickWindow window;
    window.resize(718, 750);
    std::unique_ptr<QObject> view(component.createWithInitialProperties({{"backend", backend}}));
    auto *page = qobject_cast<QQuickItem *>(view.get());
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setParentItem(window.contentItem());
    page->setSize(window.size());
    window.show();
    QTRY_VERIFY(window.isExposed());
    auto *left = findItem(page, "layoutCell1");
    auto *up = findItem(page, "layoutCell2");
    auto *split = findItem(page, "splitMode");
    QVERIFY(left && up && split);
    const auto center = [](QQuickItem *item) { return item->mapToScene(item->boundingRect().center()).toPoint(); };
    QTest::mousePress(&window, Qt::LeftButton, {}, center(left));
    QTest::mouseMove(&window, center(up));
    QTest::mouseRelease(&window, Qt::LeftButton, {}, center(up));
    QTRY_COMPARE(model.directions().value(2), "alpha");
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(split));
    QTRY_COMPARE(model.top(), "beta");
    QCOMPARE(model.bottom(), "alpha");
    QCOMPARE(model.percent(), 55);
    const auto *landing = findItem(page, "screenLanding");
    QVERIFY(landing);
    QTRY_VERIFY(landing->property("text").toString().contains("58%"));
    auto *preview = findItem(page, "exitPreview");
    QVERIFY(preview);
    page->ensurePolished();
    QTRY_VERIFY(preview->isVisible() && preview->height() > 0);
    const auto at = preview->mapToScene(QPointF(25, preview->height() * .8)).toPoint();
    QTest::mouseClick(&window, Qt::LeftButton, {}, at);
    QTRY_VERIFY(landing->property("text").toString().contains("alpha"));
    QCOMPARE(warnings.size(), 0);
  }

private:
  Arch m_arch;
  QTemporaryDir m_directory;
};

QTEST_MAIN(ScreenLayoutTests)
#include "ScreenLayoutTests.moc"
