#include "FeedParser.hpp"

#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrl>
#include <QXmlStreamReader>

namespace zfeed {

namespace {

QString local(QStringView name) { return name.toString(); }

// Reads the text of the current element. RSS and most Atom entries carry
// escaped HTML or plain text, which is returned as decoded. Inline XHTML
// (Atom type="xhtml") is serialized back to HTML.
QString readInner(QXmlStreamReader &xml) {
  QString raw;
  QString markup;
  bool nested = false;
  int depth = 0;
  while (!xml.atEnd()) {
    const auto t = xml.readNext();
    if (t == QXmlStreamReader::StartElement) {
      nested = true;
      ++depth;
      markup += QLatin1Char('<') + xml.name().toString();
      for (const auto &a : xml.attributes())
        markup += QLatin1Char(' ') + a.name().toString() + QStringLiteral("=\"") + a.value().toString().toHtmlEscaped() +
                  QLatin1Char('"');
      markup += QLatin1Char('>');
    } else if (t == QXmlStreamReader::EndElement) {
      if (depth == 0)
        return nested ? markup : raw;
      --depth;
      markup += QStringLiteral("</") + xml.name().toString() + QLatin1Char('>');
    } else if (t == QXmlStreamReader::Characters) {
      raw += xml.text().toString();
      markup += xml.text().toString().toHtmlEscaped();
    }
  }
  return nested ? markup : raw;
}

bool hasDoctype(const QByteArray &data) {
  // Only look at the prolog, before the root element.
  const QByteArray head = data.left(4096).toLower();
  const qsizetype dt = head.indexOf("<!doctype");
  if (dt < 0)
    return false;
  const qsizetype root = head.indexOf('<');
  Q_UNUSED(root);
  return true;
}

} // namespace

qint64 parseFeedDate(const QString &text) {
  const QString s = text.trimmed();
  if (s.isEmpty())
    return 0;
  QDateTime dt;
    // Cisco PSIRT: "2026-12-21 21:31:42.0" (UTC).
    static const QRegularExpression cisco(QStringLiteral("^(\\d{4}-\\d{2}-\\d{2})[ T](\\d{2}:\\d{2}:\\d{2})(\\.\\d+)?$"));
    const auto cm = cisco.match(s);
    if (cm.hasMatch()) {
      dt = QDateTime::fromString(cm.captured(1) + QLatin1Char('T') + cm.captured(2), Qt::ISODate);
      if (dt.isValid()) {
        dt.setTimeZone(QTimeZone::utc());
        return dt.toSecsSinceEpoch();
      }
    }
  dt = QDateTime::fromString(s, Qt::ISODate);
  if (dt.isValid())
    return dt.toSecsSinceEpoch();
  dt = QDateTime::fromString(s, Qt::RFC2822Date);
  if (dt.isValid())
    return dt.toSecsSinceEpoch();
  static const QLocale c = QLocale::c();
  QString t = s;
  // Drop a leading weekday.
  static const QRegularExpression weekday(QStringLiteral("^[A-Za-z]{3,9},\\s*"));
  t.remove(weekday);
  // Named zones.
  int offset = 0;
  bool haveZone = false;
  static const QRegularExpression zone(QStringLiteral("\\s+([A-Za-z]{1,5}|[+-]\\d{4})$"));
  const auto zm = zone.match(t);
  if (zm.hasMatch()) {
    const QString z = zm.captured(1).toUpper();
    if (z == QLatin1String("UT") || z == QLatin1String("GMT") || z == QLatin1String("UTC") || z == QLatin1String("Z")) {
      haveZone = true;
    } else if (z == QLatin1String("EST")) { offset = -5 * 3600; haveZone = true; }
    else if (z == QLatin1String("EDT")) { offset = -4 * 3600; haveZone = true; }
    else if (z == QLatin1String("CST")) { offset = -6 * 3600; haveZone = true; }
    else if (z == QLatin1String("CDT")) { offset = -5 * 3600; haveZone = true; }
    else if (z == QLatin1String("MST")) { offset = -7 * 3600; haveZone = true; }
    else if (z == QLatin1String("MDT")) { offset = -6 * 3600; haveZone = true; }
    else if (z == QLatin1String("PST")) { offset = -8 * 3600; haveZone = true; }
    else if (z == QLatin1String("PDT")) { offset = -7 * 3600; haveZone = true; }
    else if (z.size() == 5 && (z.startsWith(QLatin1Char('+')) || z.startsWith(QLatin1Char('-')))) {
      offset = (z.mid(1, 2).toInt() * 3600 + z.mid(3, 2).toInt() * 60) * (z.startsWith(QLatin1Char('-')) ? -1 : 1);
      haveZone = true;
    }
    if (haveZone)
      t.truncate(zm.capturedStart());
  }
  for (const char *fmt : {"d MMM yyyy HH:mm:ss", "d MMM yyyy HH:mm", "d MMM yy HH:mm:ss"}) {
    dt = c.toDateTime(t.trimmed(), QString::fromLatin1(fmt));
    if (dt.isValid())
      return dt.toSecsSinceEpoch() - offset;
  }
  return 0;
}

bool parseFeed(const QByteArray &data, ParsedFeed *out, QString *error) {
  auto fail = [&](const QString &m) {
    if (error)
      *error = m;
    return false;
  };
  if (hasDoctype(data))
    return fail(QStringLiteral("The feed contains a document type declaration, which zfeed refuses."));
  QXmlStreamReader xml(data);
  enum class Kind { Unknown, Rss, Rdf, Atom } kind = Kind::Unknown;
  ParsedItem *cur = nullptr;
  ParsedItem item;
  bool inItem = false;
  bool inChannelImage = false;
  QString channelTitle;
  QString channelLink;

  while (!xml.atEnd()) {
    const auto t = xml.readNext();
    if (t == QXmlStreamReader::DTD)
      return fail(QStringLiteral("The feed contains a document type declaration, which zfeed refuses."));
    if (t == QXmlStreamReader::StartElement) {
      const QString name = local(xml.name());
      if (kind == Kind::Unknown) {
        if (name == QLatin1String("rss"))
          kind = Kind::Rss;
        else if (name == QLatin1String("RDF"))
          kind = Kind::Rdf;
        else if (name == QLatin1String("feed"))
          kind = Kind::Atom;
        else
          return fail(QStringLiteral("This address did not return an RSS or Atom feed."));
        continue;
      }
      if (!inItem && (name == QLatin1String("item") || (kind == Kind::Atom && name == QLatin1String("entry")))) {
        inItem = true;
        item = ParsedItem();
        cur = &item;
        if (kind == Kind::Rdf)
          item.guid = xml.attributes().value(QStringLiteral("http://www.w3.org/1999/02/22-rdf-syntax-ns#"),
                                             QStringLiteral("about")).toString();
        continue;
      }
      if (!inItem && name == QLatin1String("image")) {
        inChannelImage = true;
        continue;
      }
      if (inChannelImage)
        continue;
      if (inItem) {
        if (kind == Kind::Atom && name == QLatin1String("link")) {
          const auto a = xml.attributes();
          const QString rel = a.value(QStringLiteral("rel")).toString();
          const QString href = a.value(QStringLiteral("href")).toString();
          if (!href.isEmpty() && (rel.isEmpty() || rel == QLatin1String("alternate")) && item.link.isEmpty())
            item.link = href;
          continue;
        }
        if (kind == Kind::Atom && name == QLatin1String("author")) {
          // author/name
          continue;
        }
        const QString text = readInner(xml).trimmed();
        if (name == QLatin1String("title") && item.title.isEmpty())
          item.title = text;
        else if (name == QLatin1String("link") && item.link.isEmpty())
          item.link = text;
        else if ((name == QLatin1String("guid") || name == QLatin1String("id")) && item.guid.isEmpty())
          item.guid = text;
        else if (name == QLatin1String("description") || name == QLatin1String("summary")) {
          if (item.summary.isEmpty())
            item.summary = text;
        } else if (name == QLatin1String("encoded") || name == QLatin1String("content")) {
          if (item.content.isEmpty())
            item.content = text;
        } else if ((name == QLatin1String("author") || name == QLatin1String("creator") || name == QLatin1String("name")) &&
                   item.author.isEmpty())
          item.author = plainText(text);
        else if ((name == QLatin1String("pubDate") || name == QLatin1String("published") ||
                  name == QLatin1String("updated") || name == QLatin1String("date")) &&
                 item.published == 0)
          item.published = parseFeedDate(plainText(text));
        continue;
      }
      // Channel / feed level.
      if (kind == Kind::Atom && name == QLatin1String("link")) {
        const auto a = xml.attributes();
        const QString rel = a.value(QStringLiteral("rel")).toString();
        if ((rel.isEmpty() || rel == QLatin1String("alternate")) && channelLink.isEmpty())
          channelLink = a.value(QStringLiteral("href")).toString();
        continue;
      }
      if (name == QLatin1String("title") && channelTitle.isEmpty())
        channelTitle = readInner(xml).trimmed();
      else if (name == QLatin1String("link") && channelLink.isEmpty())
        channelLink = readInner(xml).trimmed();
    } else if (t == QXmlStreamReader::EndElement) {
      const QString name = local(xml.name());
      if (inItem && (name == QLatin1String("item") || name == QLatin1String("entry"))) {
        inItem = false;
        cur = nullptr;
        if (item.title.isEmpty())
          item.title = plainText(item.summary).left(120);
        out->items << item;
      } else if (name == QLatin1String("image")) {
        inChannelImage = false;
      }
    }
  }
  Q_UNUSED(cur);
  if (xml.hasError())
    return fail(QStringLiteral("The feed is not well-formed XML (%1).").arg(xml.errorString()));
  if (kind == Kind::Unknown)
    return fail(QStringLiteral("This address did not return an RSS or Atom feed."));
  out->title = plainText(channelTitle);
  out->siteUrl = channelLink;
  return true;
}

bool parseOpml(const QByteArray &data, QList<OpmlFeed> *out, QString *error) {
  auto fail = [&](const QString &m) {
    if (error)
      *error = m;
    return false;
  };
  if (hasDoctype(data))
    return fail(QStringLiteral("The OPML file contains a document type declaration, which zfeed refuses."));
  QXmlStreamReader xml(data);
  bool root = false;
  QStringList folders;
  QList<bool> folderIsOutline;
  while (!xml.atEnd()) {
    const auto t = xml.readNext();
    if (t == QXmlStreamReader::DTD)
      return fail(QStringLiteral("The OPML file contains a document type declaration, which zfeed refuses."));
    if (t == QXmlStreamReader::StartElement) {
      const QString name = xml.name().toString();
      if (!root) {
        if (name != QLatin1String("opml"))
          return fail(QStringLiteral("This is not an OPML file."));
        root = true;
        continue;
      }
      if (name != QLatin1String("outline"))
        continue;
      const auto a = xml.attributes();
      QString url = a.value(QStringLiteral("xmlUrl")).toString();
      if (url.isEmpty())
        url = a.value(QStringLiteral("xmlurl")).toString();
      QString title = a.value(QStringLiteral("title")).toString();
      if (title.isEmpty())
        title = a.value(QStringLiteral("text")).toString();
      if (!url.isEmpty()) {
        OpmlFeed f;
        f.url = url.trimmed();
        f.title = title.trimmed();
        f.folder = folders.join(QLatin1Char('/'));
        out->append(f);
        folderIsOutline << false;
      } else {
        folders << title.trimmed();
        folderIsOutline << true;
      }

    } else if (t == QXmlStreamReader::EndElement && xml.name() == QLatin1String("outline")) {
      if (!folderIsOutline.isEmpty()) {
        if (folderIsOutline.takeLast() && !folders.isEmpty())
          folders.removeLast();
      }
    }
  }
  if (xml.hasError())
    return fail(QStringLiteral("The OPML file is not well-formed XML (%1).").arg(xml.errorString()));
  if (!root)
    return fail(QStringLiteral("This is not an OPML file."));
  return true;
}

} // namespace zfeed
