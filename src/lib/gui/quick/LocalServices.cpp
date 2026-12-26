/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LocalServices.h"

#ifdef DESKLINK_DNSSD
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QTimer>
#include <QtEndian>
#include <dns_sd.h>
#endif

namespace deskflow::gui {
#ifdef DESKLINK_DNSSD
namespace {
constexpr auto kType = "_deskflow-q._tcp";
constexpr auto kDomain = "local.";
constexpr int kMaxLookups = 32;

// Each operation owns its descriptor. Only dispose an operation after
// DNSServiceProcessResult has returned, including on the Avahi backend.
class Operation : public QObject
{
public:
  Operation(LocalServices *owner, QObject *parent) : QObject(parent), services(owner)
  {
  }
  ~Operation() override
  {
    if (notifier)
      notifier->setEnabled(false);
    if (ref)
      DNSServiceRefDeallocate(ref);
  }

  bool watch(DNSServiceErrorType result)
  {
    if (result || !ref || DNSServiceRefSockFD(ref) < 0) {
      deleteLater();
      return false;
    }
    notifier = new QSocketNotifier(DNSServiceRefSockFD(ref), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [this] {
      if (DNSServiceProcessResult(ref)) {
        notifier->setEnabled(false);
        deleteLater();
      }
    });
    return true;
  }

  DNSServiceRef ref = nullptr;
  LocalServices *services;
  QSocketNotifier *notifier = nullptr;
  QByteArray id;
  uint index = 0;
  QString name;
  quint16 port = 0;
};

void DNSSD_API addressFound(
    DNSServiceRef, DNSServiceFlags flags, uint32_t index, DNSServiceErrorType error, const char *, uint16_t type,
    uint16_t dnsClass, uint16_t length, const void *bytes, uint32_t, void *context
)
{
  auto *op = static_cast<Operation *>(context);
  if (error || !(flags & kDNSServiceFlagsAdd) || op->index != index || !bytes || length != 4 ||
      type != kDNSServiceType_A || dnsClass != kDNSServiceClass_IN)
    return;
  const QHostAddress address(qFromBigEndian<quint32>(bytes));
  QTimer::singleShot(0, op, [op, address] {
    Q_EMIT op->services->found(op->id, op->name, address, op->port, op->index);
  });
}

void DNSSD_API resolved(
    DNSServiceRef, DNSServiceFlags, uint32_t, DNSServiceErrorType error, const char *, const char *target,
    uint16_t port, uint16_t length, const unsigned char *txt, void *context
)
{
  auto *op = static_cast<Operation *>(context);
  op->notifier->setEnabled(false);
  // Resolve only mDNS hostnames, never a service-supplied internet domain.
  static const QRegularExpression local(
      QStringLiteral(R"(\A[a-zA-Z0-9_-]{1,63}\.local\.?\z)"), QRegularExpression::CaseInsensitiveOption
  );
  if (error || !target || !local.match(QString::fromLatin1(target)).hasMatch() || !port || !txt || length < 4 ||
      length != txt[0] + 1 || txt[1] != 'n' || txt[2] != '=') {
    op->deleteLater();
    return;
  }
  // Keep the A lookup on the receiving link. Fedora's system resolver
  // does not necessarily have an NSS module for .local hostnames.
  auto *query = new Operation(op->services, op);
  query->id = op->id;
  query->name = QString::fromLatin1(reinterpret_cast<const char *>(txt + 3), length - 3);
  query->port = qFromBigEndian(port);
  query->index = op->index;
  query->watch(DNSServiceQueryRecord(
      &query->ref, 0, op->index, target, kDNSServiceType_A, kDNSServiceClass_IN, addressFound, query
  ));
}

void DNSSD_API browsed(
    DNSServiceRef, DNSServiceFlags flags, uint32_t index, DNSServiceErrorType error, const char *instance, const char *,
    const char *, void *context
)
{
  auto *browser = static_cast<Operation *>(context);
  static const QRegularExpression pattern(QStringLiteral(R"(\A[a-f0-9]{32}\z)"));
  if (error || !instance || index != browser->index || browser->id == instance ||
      !pattern.match(QString::fromLatin1(instance)).hasMatch())
    return;
  const QByteArray id(instance);
  const auto children = browser->children();
  for (QObject *child : children) {
    if (child->objectName() == QString::fromLatin1(id)) {
      if (flags & kDNSServiceFlagsAdd)
        return;
      delete child;
    }
  }
  if (!(flags & kDNSServiceFlagsAdd)) {
    QTimer::singleShot(0, browser, [browser, id, index] { Q_EMIT browser->services->removed(id, index); });
    return;
  }
  if (children.size() > kMaxLookups)
    return;
  auto *lookup = new Operation(browser->services, browser);
  lookup->setObjectName(QString::fromLatin1(id));
  lookup->index = index;
  lookup->id = id;
  if (lookup->watch(DNSServiceResolve(&lookup->ref, 0, index, instance, kType, kDomain, resolved, lookup)))
    QTimer::singleShot(6000, lookup, &QObject::deleteLater);
}
} // namespace
#endif

LocalServices::LocalServices(const QByteArray &id, const QList<QNetworkInterface> &links) : m_id(id), m_links(links)
{
}

bool LocalServices::start(const QString &name, quint16 port)
{
#ifdef DESKLINK_DNSSD
  if (port && name.size() <= 253) {
    const auto txt = QByteArray(1, static_cast<char>(name.size() + 2)) + "n=" + name.toLatin1();
    for (const auto &link : m_links) {
      auto *op = new Operation(this, this);
      op->watch(DNSServiceRegister(
          &op->ref, 0, link.index(), m_id.constData(), kType, kDomain, nullptr, qToBigEndian(port), txt.size(),
          txt.constData(), nullptr, nullptr
      ));
    }
  }
  refresh();
  return m_search != nullptr;
#else
  Q_UNUSED(name);
  Q_UNUSED(port);
  return false;
#endif
}

void LocalServices::refresh()
{
#ifdef DESKLINK_DNSSD
  delete m_search;
  m_search = new QObject(this);
  bool active = false;
  for (const auto &link : m_links) {
    auto *op = new Operation(this, m_search);
    op->id = m_id;
    op->index = link.index();
    active |= op->watch(DNSServiceBrowse(&op->ref, 0, op->index, kType, kDomain, browsed, op));
  }
  if (!active) {
    delete m_search;
    m_search = nullptr;
  }
#endif
}
} // namespace deskflow::gui
