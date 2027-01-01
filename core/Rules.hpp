#pragma once

#include "Store.hpp"

#include <QSqlDatabase>

namespace zfeed {

// Lower-case ASCII/punycode host without scheme, path, port, leading "www."
// is kept as typed except a leading "*." or ".". Empty if not a domain.
QString normalizeDomain(const QString &input);

// True when host equals domain or is a subdomain of it.
bool domainMatches(const QString &host, const QString &domain);

// Case-insensitive whole-word match of a keyword or phrase in plain text.
bool textMatches(const QString &text, const QString &pattern);

// The enabled rules that match this item.
QList<Rule> matchingRules(const Item &item, const QString &feedHost, const QList<Rule> &rules);

// Records matches in item_hidden. Returns true if the item is hidden.
bool hideItem(QSqlDatabase db, qint64 itemId, const QList<Rule> &rules);

// The opt-in mainstream news preset (stored disabled-by-absence until chosen).
QStringList newsPresetDomains();

} // namespace zfeed
