#pragma once

#include "Store.hpp"

#include <QByteArray>
#include <QString>

namespace zfeed {

// RSS 2.0, RSS 1.0 (RDF) and Atom. Returns false with *error set when the
// document is not a feed. DTDs are refused.
bool parseFeed(const QByteArray &data, ParsedFeed *out, QString *error = nullptr);

struct OpmlFeed {
  QString url;
  QString title;
  QString folder;
};

// OPML 1.0/2.0 subscription lists. Nested outlines become "Folder/Subfolder".
bool parseOpml(const QByteArray &data, QList<OpmlFeed> *out, QString *error = nullptr);

// Feed dates: RFC 822/1123, ISO 8601, and "yyyy-MM-dd HH:mm:ss[.z]". 0 if unknown.
qint64 parseFeedDate(const QString &text);

} // namespace zfeed
