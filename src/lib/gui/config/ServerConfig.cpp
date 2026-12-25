/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ServerConfig.h"

#include "common/Hotkey.h"
#include "common/Settings.h"

#include <QAbstractButton>
#include <QPushButton>

using enum ComputerConfig::SwitchCorner;
using enum ComputerConfig::Fix;

static const struct
{
  int x;
  int y;
  const char *name;
} neighbourDirs[] = {
    {1, 0, "right"},
    {-1, 0, "left"},
    {0, -1, "up"},
    {0, 1, "down"},

};

static bool validEdge(const ServerConfig::RightEdge &edge, const QStringList &neighbors)
{
  if (edge.top.isEmpty() || !neighbors.contains(edge.top))
    return false;

  if (edge.bottom.isEmpty())
    return edge.percent >= 0 && edge.percent <= 40;
  return edge.top != edge.bottom && neighbors.contains(edge.bottom) && edge.percent >= 15 && edge.percent <= 85;
}

ServerConfig::ServerConfig(int columns, int rows) : m_computers(columns), m_columns(columns), m_rows(rows)
{
  recall();
}

bool ServerConfig::save(const QString &fileName) const
{
  QFile file(fileName);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    return false;

  save(file);
  file.close();

  return true;
}

bool ServerConfig::operator==(const ServerConfig &sc) const
{
  return m_computers == sc.m_computers && m_Hotkeys == sc.m_Hotkeys && m_rightEdge == sc.m_rightEdge;
}

void ServerConfig::save(QFile &file) const
{
  QTextStream outStream(&file);
  outStream << *this;
}

void ServerConfig::setupComputers()
{
  computers().clear();
  hotkeys().clear();

  // There must always be computer objects for each cell in the computers QList.
  // Unused computers are identified by having an empty name.
  for (int i = 0; i < m_columns * m_rows; i++)
    addComputer(Computer());
}

void ServerConfig::commit()
{
  qDebug("committing server config");

  settings().beginGroup("internalConfig");
  settings().remove("");

  settings().beginWriteArray("screens");
  for (int i = 0; i < computers().size(); i++) {
    settings().setArrayIndex(i);
    const auto &computer = computers()[i];
    computer.saveSettings(settings());
    auto computerName = Settings::value(Settings::Core::ComputerName).toString();
    if (computer.isServer() && computerName != computer.name()) {
      Settings::setValue(Settings::Core::ComputerName, computer.name());
    }
  }
  settings().endArray();

  m_rightEdge = rightEdge();
  if (!m_rightEdge.top.isEmpty()) {
    settings().setValue("rightEdge/top", m_rightEdge.top);
    settings().setValue("rightEdge/bottom", m_rightEdge.bottom);
    settings().setValue("rightEdge/percent", m_rightEdge.percent);
  }

  settings().beginWriteArray("hotkeys");
  for (int i = 0; i < hotkeys().size(); i++) {
    settings().setArrayIndex(i);
    hotkeys()[i].saveSettings(settings().get());
  }
  settings().endArray();

  settings().endGroup();
}

bool ServerConfig::apply(ServerConfig candidate)
{
  if (useExternalConfig() || !Settings::isWritable())
    return false;

  candidate.commit();
  settings().sync();
  if (settings().get().status() != QSettings::NoError) {
    commit();
    settings().sync();
    return false;
  }
  *this = std::move(candidate);
  return true;
}

void ServerConfig::recall()
{
  qDebug("recalling server config");

  settings().beginGroup("internalConfig");

  m_columns = Settings::value(Settings::Server::GridWidth).toInt();
  m_rows = Settings::value(Settings::Server::GridHeight).toInt();
  m_computers = ComputerList(m_columns);

  // we need to know the number of columns and rows before we can set up
  // ourselves
  setupComputers();

  int numComputers = settings().beginReadArray("screens");
  Q_ASSERT(numComputers <= computers().size());
  for (int i = 0; i < numComputers; i++) {
    settings().setArrayIndex(i);
    computers()[i].loadSettings(settings());
    if (getServerName() == computers()[i].name()) {
      computers()[i].markAsServer();
    }
  }
  settings().endArray();

  m_rightEdge.top = settings().value("rightEdge/top").toString();
  m_rightEdge.bottom = settings().value("rightEdge/bottom").toString();
  m_rightEdge.percent = settings().value("rightEdge/percent", -1).toInt();
  m_rightEdge = rightEdge();

  int numHotkeys = settings().beginReadArray("hotkeys");
  for (int i = 0; i < numHotkeys; i++) {
    settings().setArrayIndex(i);
    Hotkey h;
    h.loadSettings(settings().get());
    hotkeys().append(h);
  }
  settings().endArray();

  settings().endGroup();
}

int ServerConfig::adjacentComputerIndex(int idx, int deltaColumn, int deltaRow) const
{
  if (computers()[idx].isNull())
    return -1;

  // if we're at the left or right end of the table, don't find results going
  // further left or right
  if ((deltaColumn > 0 && (idx + 1) % m_columns == 0) || (deltaColumn < 0 && idx % m_columns == 0))
    return -1;

  int arrayPos = idx + deltaColumn + deltaRow * m_columns;

  if (arrayPos >= computers().size() || arrayPos < 0)
    return -1;

  return arrayPos;
}

QList<int> ServerConfig::neighborIndices() const
{
  QList<int> indices;
  for (int i = 0; i < m_computers.size(); ++i) {
    if (!m_computers.at(i).isServer())
      continue;

    if (!indices.isEmpty() || m_computers.at(i).isNull())
      return {};

    for (const auto &dir : neighbourDirs) {
      const int index = adjacentComputerIndex(i, dir.x, dir.y);
      if (index < 0)
        return {};
      indices.append(index);
    }
  }
  return indices;
}

QStringList ServerConfig::gridNeighbors() const
{
  QStringList neighbors;
  int occupied = 1;
  for (int index : neighborIndices()) {
    const auto &name = m_computers.at(index).name();
    if (!name.isEmpty()) {
      if (neighbors.contains(name, Qt::CaseInsensitive) || !name.compare(getServerName(), Qt::CaseInsensitive))
        return {};
      ++occupied;
    }
    neighbors.append(name);
  }
  return occupied == numComputers() ? neighbors : QStringList{};
}

bool ServerConfig::moveNeighbor(int from, int to)
{
  const auto neighbors = gridNeighbors();
  if (useExternalConfig() || neighbors.value(from).isEmpty() || to < 0 || to >= neighbors.size())
    return false;

  const auto indices = neighborIndices();
  m_computers.swapItemsAt(indices.at(from), indices.at(to));
  m_rightEdge = {};
  return true;
}

ServerConfig::RightEdge ServerConfig::rightEdge() const
{
  // A legacy grid edit can remove either endpoint or move the top screen away from the right side.
  if (!m_rightEdge.top.isEmpty()) {
    const auto neighbors = gridNeighbors();
    if (neighbors.value(0) == m_rightEdge.top && validEdge(m_rightEdge, neighbors))
      return m_rightEdge;
  }
  return {};
}

bool ServerConfig::setRightEdge(const RightEdge &edge)
{
  if (useExternalConfig())
    return false;

  if (!edge.top.isEmpty()) {
    const auto neighbors = gridNeighbors();
    if (!validEdge(edge, neighbors) || !moveNeighbor(neighbors.indexOf(edge.top), 0))
      return false;
  } else if (edge != RightEdge{}) {
    return false;
  }

  m_rightEdge = edge;
  return true;
}

QTextStream &operator<<(QTextStream &outStream, const ServerConfig &config)
{
  outStream << "section: links" << Qt::endl;

  const auto edge = config.rightEdge();
  const bool divided = !edge.top.isEmpty();
  const auto upper = QStringLiteral("(%1,%2)")
                         .arg(edge.bottom.isEmpty() ? edge.percent : 0)
                         .arg(edge.bottom.isEmpty() ? 100 - edge.percent : edge.percent);
  const auto lower = QStringLiteral("(%1,100)").arg(edge.percent);

  for (int i = 0; const auto &computer : config.computers()) {
    if (!computer.isNull()) {
      outStream << "\t" << computer.name() << ":\n";
      if (divided && computer.isServer()) {
        outStream << "\t\tright" << upper << " = " << edge.top << Qt::endl;
        if (!edge.bottom.isEmpty())
          outStream << "\t\tright" << lower << " = " << edge.bottom << Qt::endl;
      }
      const bool returnsToEdge = divided && (computer.name() == edge.top || computer.name() == edge.bottom);
      if (returnsToEdge) {
        outStream << "\t\tleft = " << config.getServerName() << (computer.name() == edge.top ? upper : lower)
                  << Qt::endl;
      }

      for (const auto &neighbour : std::as_const(neighbourDirs)) {
        int idx = config.adjacentComputerIndex(i, neighbour.x, neighbour.y);
        if (idx == -1 || config.computers()[idx].isNull())
          continue;
        const auto &name = config.computers()[idx].name();
        if (returnsToEdge || (divided && (name == edge.top || name == edge.bottom)))
          continue;
        outStream << "\t\t" << neighbour.name << " = " << name << Qt::endl;
      }
    }
    i++;
  }

  outStream << "end" << Qt::endl << Qt::endl;

  outStream << "section: options" << Qt::endl;

  for (const Hotkey &hotkey : config.hotkeys())
    outStream << hotkey;

  outStream << "end" << Qt::endl << Qt::endl;

  return outStream;
}

int ServerConfig::numComputers() const
{
  int rval = 0;

  for (const Computer &s : computers()) {
    if (!s.isNull())
      rval++;
  }

  return rval;
}

QString ServerConfig::getServerName() const
{
  return Settings::value(Settings::Core::ComputerName).toString();
}

void ServerConfig::updateServerName()
{
  for (auto &computer : computers()) {
    if (computer.isServer()) {
      const auto oldName = computer.name();
      computer.setName(getServerName());
      for (auto &key : m_Hotkeys) {
        for (int i = 0; i < key.actions().size(); ++i) {
          auto &action = key.actionAt(i);
          if (action.switchComputerName() == oldName)
            action.setSwitchComputerName(computer.name());
          if (action.typeComputerNames().contains(oldName)) {
            action.removeComputer(oldName);
            action.addComputer(computer.name());
          }
        }
      }
      break;
    }
  }
}

bool ServerConfig::mapModifiers(
    const QString &name, KeyboardModifier superKey, KeyboardModifier control, KeyboardModifier alt
)
{
  int index = -1;
  if (useExternalConfig() || !findComputerName(name, index) || m_computers.at(index).isServer())
    return false;
  for (auto key : {superKey, control, alt}) {
    if (key < KeyboardModifier::Shift || key > KeyboardModifier::None)
      return false;
  }
  m_computers[index].setModifier(KeyboardModifier::Super, static_cast<int>(superKey));
  m_computers[index].setModifier(KeyboardModifier::Ctrl, static_cast<int>(control));
  m_computers[index].setModifier(KeyboardModifier::Alt, static_cast<int>(alt));
  return true;
}

QString ServerConfig::configFile() const
{
  return Settings::value(Settings::Server::ExternalConfigFile).toString();
}

bool ServerConfig::useExternalConfig() const
{
  return Settings::value(Settings::Server::ExternalConfig).toBool();
}

bool ServerConfig::isFull() const
{
  bool isFull = true;

  for (const auto &computer : computers()) {
    if (computer.isNull()) {
      isFull = false;
      break;
    }
  }

  return isFull;
}

bool ServerConfig::computerExists(const QString &computerName) const
{
  bool isExists = false;

  for (const auto &computer : computers()) {
    if (!computer.isNull() && computer.name() == computerName) {
      isExists = true;
      break;
    }
  }

  return isExists;
}

bool ServerConfig::ensureServer()
{
  int serverIndex = -1;
  const auto computerName = getServerName();
  if (computerName.isEmpty() || useExternalConfig())
    return false;

  if (findComputerName(computerName, serverIndex)) {
    m_computers[serverIndex].markAsServer();
    return true;
  }

  return fixNoServer(computerName, serverIndex);
}

void ServerConfig::addClient(const QString &clientName)
{
  if (!ensureServer())
    return;

  m_computers.addComputerByPriority(Computer(clientName));
}

void ServerConfig::setConfigFile(const QString &configFile) const
{
  Settings::setValue(Settings::Server::ExternalConfigFile, configFile);
}

void ServerConfig::setUseExternalConfig(bool useExternalConfig) const
{
  Settings::setValue(Settings::Server::ExternalConfig, useExternalConfig);
}

bool ServerConfig::findComputerName(const QString &name, int &index)
{
  bool found = false;
  for (int i = 0; i < computers().size(); i++) {
    if (!computers()[i].isNull() && computers()[i].name().compare(name) == 0) {
      index = i;
      found = true;
      break;
    }
  }
  return found;
}

bool ServerConfig::fixNoServer(const QString &name, int &index)
{
  const int serverDefaultIndex = m_rows / 2 * m_columns + m_columns / 2;
  bool fixed = false;
  if (serverDefaultIndex >= 0 && serverDefaultIndex < m_computers.size() &&
      m_computers.at(serverDefaultIndex).isNull()) {
    m_computers[serverDefaultIndex].setName(name);
    m_computers[serverDefaultIndex].markAsServer();
    index = serverDefaultIndex;
    fixed = true;
  }

  return fixed;
}

QSettingsProxy &ServerConfig::settings()
{
  return Settings::proxy();
}
