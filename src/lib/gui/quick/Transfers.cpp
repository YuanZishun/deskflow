/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "Transfers.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>

#ifdef Q_OS_MACOS
#include <stdio.h>
#elif defined(Q_OS_LINUX)
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace deskflow::gui {
namespace {
constexpr qint64 kMaxFile = 256 * 1024 * 1024;
constexpr qint64 kMaxText = 64 * 1024;
constexpr qint64 kChunk = 8192; // Base64 plus JSON fits one channel message.
constexpr int kConfirmMs = 90000;
constexpr int kTimeoutMs = 15000;
constexpr int kMaxEntries = 128;

bool validFileName(const QString &name)
{
  // Only a single visible basename is allowed, including on Windows.
  static const QRegularExpression invalid(
      R"([<>:"/\\|?*\p{C}]|^(?:CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9]) *(?:\.|$))", QRegularExpression::CaseInsensitiveOption
  );
  const auto normalized = name.normalized(QString::NormalizationForm_KC);
  return !normalized.isEmpty() && name.toUtf8().size() <= 200 && normalized.trimmed() == normalized &&
         !normalized.startsWith('.') && !normalized.endsWith('.') && !invalid.match(normalized).hasMatch();
}

QByteArray packet(const QJsonObject &object)
{
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool publishFolder(const QString &from, const QString &to)
{
  // A destination created while receiving must never be replaced, even if empty.
  if (QFileInfo::exists(to) || QFileInfo(to).isSymLink())
    return false;
#ifdef Q_OS_MACOS
  return renamex_np(QFile::encodeName(from), QFile::encodeName(to), RENAME_EXCL) == 0;
#elif defined(Q_OS_LINUX) && defined(SYS_renameat2)
  return syscall(
             SYS_renameat2, AT_FDCWD, QFile::encodeName(from).constData(), AT_FDCWD, QFile::encodeName(to).constData(),
             1 /* RENAME_NOREPLACE */
         ) == 0;
#elif defined(Q_OS_WIN)
  return QDir().rename(from, to);
#else
  // Keep the single-file protocol available on systems without an exclusive directory rename.
  return false;
#endif
}
} // namespace

struct Transfers::Folder
{
  // The manifest travels as part of the authenticated offer. Each pair
  // contains a relative path and byte count, with -1 denoting a directory.
  QJsonArray entries;
  QString root;
  std::unique_ptr<QTemporaryDir> stage;
  QFile stream;
  int index = 0;
  qint64 end = 0;
  qint64 currentSize = 0;

  bool valid(qint64 expectedSize) const
  {
    if (entries.size() > kMaxEntries)
      return false;
    QSet<QString> names, directories;
    for (const auto &entry : entries) {
      const auto item = entry.toArray();
      if (item.size() != 2)
        return false;
      const auto path = item.at(0).toString();
      const auto parts = path.split('/');
      const auto size = item.at(1).toInteger(-2);
      const auto key = path.normalized(QString::NormalizationForm_KC).toCaseFolded();
      if (size < -1 || size > expectedSize || parts.size() > 12 || names.contains(key) ||
          !std::ranges::all_of(parts, validFileName) ||
          (parts.size() > 1 && !directories.contains(path.left(path.lastIndexOf('/')))))
        return false;
      names.insert(key);
      if (size == -1)
        directories.insert(path);
      else
        expectedSize -= size;
    }
    return expectedSize == 0;
  }

  bool scan(const QString &directory, qint64 &size)
  {
    root = directory;
    size = 0;
    QDirIterator files(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System, QDirIterator::Subdirectories);
    while (files.hasNext()) {
      const auto info = files.nextFileInfo();
      if (entries.size() >= kMaxEntries || info.isSymLink() || info.isJunction() || !info.isReadable() ||
          (!info.isFile() && !info.isDir()) || (info.isFile() && info.size() > kMaxFile - size))
        return false;
      const auto bytes = info.isDir() ? -1 : info.size();
      entries.append(QJsonArray{QDir(root).relativeFilePath(info.absoluteFilePath()), bytes});
      if (bytes >= 0)
        size += bytes;
    }
    return valid(size) && QJsonDocument(entries).toJson(QJsonDocument::Compact).size() <= 11500;
  }

  // Open a single regular file at a time. Never traverse a link supplied
  // after the manifest was built or create an entry outside our staging tree.
  bool advance(qint64 offset)
  {
    if (end > offset)
      return true;
    if (stream.isOpen()) {
      if (stage && !stream.flush())
        return false;
      stream.close();
    }
    while (index < entries.size()) {
      const auto item = entries.at(index++).toArray();
      const QString path = QDir(root).filePath(item.at(0).toString());
      currentSize = item.at(1).toInteger();
      const QFileInfo info(path);
      if (info.isSymLink() || info.isJunction() ||
          QFileInfo(info.absolutePath()).canonicalFilePath() != info.absolutePath())
        return false;
      if (currentSize == -1) {
        if (stage ? !QDir().mkdir(path) : !info.isDir())
          return false;
        continue;
      }
      if (!stage && (!info.isFile() || info.size() != currentSize))
        return false;
      stream.setFileName(path);
      if (!stream.open(stage ? QIODevice::WriteOnly | QIODevice::NewOnly : QIODevice::ReadOnly))
        return false;
      if (currentSize > 0) {
        end += currentSize;
        return true;
      }
      stream.close();
    }
    return true;
  }
};

Transfers::Transfers()
{
  m_timeout.setSingleShot(true);
  connect(&m_timeout, &QTimer::timeout, this, [this] { finish({}, tr("投送超时，请重新发送。")); });
}

Transfers::~Transfers()
{
  if (m_channel) {
    disconnect(m_channel, nullptr, this, nullptr);
    m_channel->close();
  }
}

void Transfers::sendFile(const QString &host, const QUrl &url)
{
  if (active())
    return;
  const QFileInfo info(url.toLocalFile());
  if (!url.isLocalFile() || !url.host().isEmpty() || !info.isAbsolute() || info.isSymLink() || info.isJunction() ||
      (!info.isFile() && !info.isDir()) || !validFileName(info.fileName()))
    return finish({}, tr("请选择本地文件或文件夹，不支持链接或特殊文件名。"));

  if (info.isDir()) {
    m_folder = std::make_unique<Folder>();
    if (!info.isReadable() || info.canonicalFilePath().isEmpty() || !m_folder->scan(info.canonicalFilePath(), m_size))
      return finish({}, tr("无法投送，请检查链接、文件权限、名称或文件夹大小与层级限制。"));
  } else {
    m_source.setFileName(info.absoluteFilePath());
    if (!m_source.open(QIODevice::ReadOnly))
      return finish({}, tr("无法读取文件。"));
    m_size = m_source.size();
    if (m_size < 0 || m_size > kMaxFile)
      return finish({}, tr("文件不能超过 256 MiB。"));
  }
  m_title = info.fileName();
  m_textMode = false;
  start(host);
}

void Transfers::sendText(const QString &host, const QString &text)
{
  if (active())
    return;
  if (text.isEmpty() || text.size() > kMaxText || text.toUtf8().size() > kMaxText)
    return finish({}, tr("请输入不超过 64 KiB 的文本。"));
  m_payload = text.toUtf8();
  m_size = m_payload.size();
  m_title = tr("纯文本");
  m_textMode = true;
  start(host);
}

void Transfers::sendClipboardFile(const QString &host, const QString &format, QByteArray bytes)
{
  if (active())
    return;
  if (bytes.isEmpty() || bytes.size() > 16 * 1024 * 1024 || (format != "image" && format != "html"))
    return finish({}, tr("剪贴板数据格式或大小无效。"));
  // Use the file offer/accept protocol. Never render HTML on the recipient,
  // assign a runnable extension, or silently overwrite the local clipboard.
  m_title = format == "image" ? QStringLiteral("Clipboard.png") : QStringLiteral("Clipboard.html.txt");
  m_textMode = false;
  m_payload = std::move(bytes);
  m_size = m_payload.size();
  start(host);
}

void Transfers::start(const QString &host)
{
  if (host.isEmpty())
    return finish({}, tr("请先选择已配对的电脑。"));
  m_peer = host;
  m_offset = 0;
  m_error.clear();
  m_receivedText.clear();
  m_state = State::Opening;
  m_status = tr("正在连接");
  m_timeout.start(kTimeoutMs);
  const auto id = ++m_requestId;
  Q_EMIT changed();
  Q_EMIT openChannel(host, id);
}

void Transfers::failed(quint64 requestId, const QString &error)
{
  if (m_state == State::Opening && m_requestId == requestId)
    finish({}, error.isEmpty() ? tr("无法连接到目标电脑。") : error);
}

void Transfers::attach(SecureChannel *channel)
{
  m_channel = channel;
  connect(channel, &SecureChannel::message, this, &Transfers::handle);
  const auto interrupted = [this] { finish({}, tr("连接中断，投送未完成。")); };
  connect(channel, &SecureChannel::failed, this, interrupted);
  connect(channel, &QObject::destroyed, this, interrupted);
  m_progress.start();
  m_timeout.start(kConfirmMs);
}

void Transfers::opened(quint64 requestId, SecureChannel *channel)
{
  if (m_state != State::Opening || m_requestId != requestId)
    return channel->close();
  attach(channel);
  m_state = State::Sending;
  m_status = tr("等待对方接收");
  QJsonObject offer{
      {"type", "offer"},
      {"kind", m_textMode ? "text" : "file"},
      {"size", m_size},
      {"name", m_textMode ? QString() : m_title}
  };
  if (m_folder) {
    offer.insert("kind", "folder");
    offer.insert("items", m_folder->entries);
  }
  send(offer);
  Q_EMIT changed();
}

void Transfers::incoming(const QString &name, SecureChannel *channel, const QJsonObject &offer)
{
  const auto size = offer.value("size").toInteger(-1);
  const auto file = offer.value("name").toString();
  const auto kind = offer.value("kind").toString();
  const bool validText = kind == "text" && size > 0 && size <= kMaxText && file.isEmpty();
  const bool validFile = size >= 0 && size <= kMaxFile && validFileName(file);
  std::unique_ptr<Folder> folder;
  if (kind == "folder" && validFile && offer.value("items").isArray()) {
    folder = std::make_unique<Folder>();
    folder->entries = offer.value("items").toArray();
    if (!folder->valid(size))
      folder.reset();
  }
  if (active() || offer.value("type") != "offer" || !(validText || (kind == "file" && validFile) || folder)) {
    channel->write(packet({{"type", "reject"}}));
    return channel->close();
  }
  attach(channel);
  ++m_offerId;
  m_folder = std::move(folder);
  m_textMode = kind == "text";
  m_peer = name;
  m_title = m_textMode ? tr("纯文本") : file;
  m_size = size;
  m_offset = 0;
  m_error.clear();
  m_receivedText.clear();
  m_state = State::Offered;
  m_status = tr("等待你确认接收");
  Q_EMIT changed();
}

void Transfers::accept(const QUrl &folder)
{
  if (!pending())
    return;
  if (!m_textMode) {
    const QFileInfo directory(folder.toLocalFile());
    const auto canonical = directory.canonicalFilePath();
    if (!folder.isLocalFile() || !folder.host().isEmpty() || !directory.isAbsolute() || !directory.isDir() ||
        directory.isSymLink() || directory.isJunction() || canonical.isEmpty()) {
      m_error = tr("请选择本地文件夹。");
      Q_EMIT changed();
      return;
    }
    const QDir dir(canonical);
    m_destination = dir.filePath(m_title);
    if (QFileInfo::exists(m_destination) || QFileInfo(m_destination).isSymLink()) {
      m_error = tr("已有同名文件，请改选其他文件夹。");
      Q_EMIT changed();
      return;
    }
    const auto path = dir.filePath(".deskflow-XXXXXX");
    if (m_folder) {
      m_folder->stage = std::make_unique<QTemporaryDir>(path);
      if (!m_folder->stage->isValid())
        return finish({}, tr("无法创建临时文件夹。"));
      m_folder->root = m_folder->stage->path();
    } else {
      m_target = std::make_unique<QTemporaryFile>(path);
      if (!m_target->open())
        return finish({}, tr("无法创建临时文件。"));
    }
  }
  m_state = State::Receiving;
  m_status = tr("接收中");
  m_error.clear();
  m_timeout.start(kTimeoutMs);
  receiveNext();
  Q_EMIT changed();
}

void Transfers::receiveNext()
{
  if (m_folder && !m_folder->advance(m_offset))
    return finish({}, tr("无法写入文件夹，请检查路径和权限。"));
  if (m_offset < m_size)
    return send({{"type", "next"}, {"offset", m_offset}});

  if (m_textMode) {
    if (!m_payload.isValidUtf8())
      return finish({}, tr("文本格式无效。"));
    m_receivedText = QString::fromUtf8(m_payload);
  } else if (m_folder) {
    if (!publishFolder(m_folder->root, m_destination))
      return finish({}, tr("无法保存文件夹，请检查同名文件和系统支持。"));
    m_folder->stage->setAutoRemove(false);
  } else {
    // Rename within the chosen directory. QTemporaryFile::rename refuses
    // replacement even if a competing file appeared after confirmation.
    if (!m_target->flush() || !m_target->rename(m_destination))
      return finish({}, tr("保存失败，请检查剩余空间和文件名冲突。"));
    m_target->setAutoRemove(false);
  }
  m_channel->write(packet({{"type", "done"}}));
  finish(tr("已接收"));
}

void Transfers::send(const QJsonObject &object)
{
  if (!m_channel || !m_channel->write(packet(object)))
    finish({}, tr("发送中断。"));
}

void Transfers::handle(const QByteArray &message)
{
  const auto object = QJsonDocument::fromJson(message).object();
  const auto type = object.value("type").toString();
  if (type == "reject" || type == "cancel")
    return finish(type == "reject" ? tr("对方未接收") : tr("对方已取消"));

  if (m_state == State::Sending && type == "done" && m_offset == m_size)
    return finish(tr("对方已接收"));

  if (m_folder && m_state == State::Sending && !m_folder->advance(m_offset))
    return finish({}, tr("源文件夹发生变化或无法读取。"));
  const auto count = std::min(kChunk, (m_folder ? m_folder->end : m_size) - m_offset);
  if (!count || object.value("offset").toInteger(-1) != m_offset)
    return finish({}, tr("投送数据不完整。"));

  m_timeout.start(kTimeoutMs);
  if (m_state == State::Sending && type == "next") {
    QFile &source = m_folder ? m_folder->stream : m_source;
    const auto bytes = !m_payload.isEmpty() ? m_payload.mid(m_offset, count) : source.read(count);
    if (bytes.size() != count || (m_payload.isEmpty() && source.size() != (m_folder ? m_folder->currentSize : m_size)))
      return finish({}, tr("源文件已更改或无法读取。"));
    m_status = tr("发送中");
    send({{"type", "data"}, {"offset", m_offset}, {"bytes", QString::fromLatin1(bytes.toBase64())}});
    if (active())
      m_offset += count;
  } else if (m_state == State::Receiving && type == "data") {
    const auto bytes = QByteArray::fromBase64Encoding(
        object.value("bytes").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors
    );
    if (!bytes || bytes.decoded.size() != count)
      return finish({}, tr("投送数据无效。"));
    if (m_textMode)
      m_payload.append(bytes.decoded);
    else if ((m_folder ? m_folder->stream : *m_target).write(bytes.decoded) != count)
      return finish({}, tr("写入失败，请检查剩余空间。"));
    m_offset += count;
    receiveNext();
  } else {
    return finish({}, tr("投送请求无效。"));
  }
  if (active() && (m_offset == count || m_progress.elapsed() >= 100)) {
    m_progress.restart();
    Q_EMIT changed();
  }
}

void Transfers::cancel()
{
  if (!active())
    return;
  if (m_channel)
    m_channel->write(packet({{"type", pending() ? "reject" : "cancel"}}));
  finish(pending() ? tr("已拒绝接收") : tr("已取消"));
}

void Transfers::finish(const QString &status, const QString &error)
{
  m_timeout.stop();
  if (m_channel) {
    disconnect(m_channel, nullptr, this, nullptr);
    m_channel->close();
    m_channel.clear();
  }
  m_target.reset();
  m_folder.reset();
  m_source.close();
  m_payload.clear();
  m_state = State::Idle;
  m_status = status;
  m_error = error;
  Q_EMIT changed();
}

void Transfers::dismiss()
{
  if (!active()) {
    m_status.clear();
    m_error.clear();
    m_receivedText.clear();
    Q_EMIT changed();
  }
}

} // namespace deskflow::gui
