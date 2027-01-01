#include "Rules.hpp"

#include <QRegularExpression>
#include <QSqlQuery>
#include <QUrl>
#include <QVariant>

namespace zfeed {

QString normalizeDomain(const QString &input) {
  QString s = input.trimmed().toLower();
  if (s.contains(QLatin1String("://")))
    s = hostOf(s);
  if (s.startsWith(QLatin1String("*.")))
    s = s.mid(2);
  while (s.startsWith(QLatin1Char('.')))
    s.remove(0, 1);
  const qsizetype slash = s.indexOf(QLatin1Char('/'));
  if (slash >= 0)
    s.truncate(slash);
  const qsizetype colon = s.indexOf(QLatin1Char(':'));
  if (colon >= 0)
    s.truncate(colon);
  if (s.endsWith(QLatin1Char('.')))
    s.chop(1);
  if (s.isEmpty() || !s.contains(QLatin1Char('.')))
    return {};
  // Internationalized names are stored as punycode, like URL hosts.
  const QString ascii = QString::fromLatin1(QUrl::toAce(s));
  static const QRegularExpression ok(QStringLiteral("^[a-z0-9]([a-z0-9-]*[a-z0-9])?(\\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)+$"));
  if (!ok.match(ascii).hasMatch())
    return {};
  return ascii;
}

bool domainMatches(const QString &host, const QString &domain) {
  if (host.isEmpty() || domain.isEmpty())
    return false;
  const QString h = host.toLower();
  const QString d = domain.toLower();
  return h == d || h.endsWith(QLatin1Char('.') + d);
}

bool textMatches(const QString &text, const QString &pattern) {
  const QString p = pattern.simplified();
  if (p.isEmpty() || text.isEmpty())
    return false;
  // Whole words: the match may not touch a letter, digit or underscore.
  const QString re = QStringLiteral("(?<![\\p{L}\\p{N}_])") + QRegularExpression::escape(p) +
                     QStringLiteral("(?![\\p{L}\\p{N}_])");
  QRegularExpression rx(re, QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
  return rx.isValid() && rx.match(text).hasMatch();
}

QList<Rule> matchingRules(const Item &item, const QString &feedHost, const QList<Rule> &rules) {
  QList<Rule> hits;
  const QString title = plainText(item.title);
  const QString summary = plainText(item.summary.isEmpty() ? item.content : item.summary);
  const QString author = plainText(item.author);
  for (const Rule &r : rules) {
    if (!r.enabled)
      continue;
    bool hit = false;
    if (r.kind == QLatin1String("domain")) {
      hit = domainMatches(item.domain, r.pattern) || domainMatches(feedHost, r.pattern);
    } else {
      hit = textMatches(title, r.pattern) || textMatches(summary, r.pattern) || textMatches(author, r.pattern);
    }
    if (hit)
      hits << r;
  }
  return hits;
}

bool hideItem(QSqlDatabase db, qint64 itemId, const QList<Rule> &rules) {
  QSqlQuery q(db);
  q.prepare(QStringLiteral("SELECT i.title, i.summary, i.content, i.author, i.domain, f.url FROM items i "
                           "JOIN feeds f ON f.id = i.feed_id WHERE i.id = ?"));
  q.addBindValue(itemId);
  if (!q.exec() || !q.next())
    return false;
  Item item;
  item.title = q.value(0).toString();
  item.summary = q.value(1).toString();
  item.content = q.value(2).toString();
  item.author = q.value(3).toString();
  item.domain = q.value(4).toString();
  const QString feedHost = hostOf(q.value(5).toString());
  const QList<Rule> hits = matchingRules(item, feedHost, rules);
  for (const Rule &r : hits) {
    QSqlQuery ins(db);
    ins.prepare(QStringLiteral("INSERT OR IGNORE INTO item_hidden(item_id, rule_id) VALUES (?, ?)"));
    ins.addBindValue(itemId);
    ins.addBindValue(r.id);
    ins.exec();
  }
  return !hits.isEmpty();
}

QStringList newsPresetDomains() {
  return {QStringLiteral("nytimes.com"),      QStringLiteral("washingtonpost.com"), QStringLiteral("wsj.com"),
          QStringLiteral("cnn.com"),         QStringLiteral("foxnews.com"),        QStringLiteral("bbc.com"),
          QStringLiteral("bbc.co.uk"),       QStringLiteral("nbcnews.com"),        QStringLiteral("cbsnews.com"),
          QStringLiteral("abcnews.go.com"),  QStringLiteral("npr.org"),            QStringLiteral("theguardian.com"),
          QStringLiteral("reuters.com"),     QStringLiteral("apnews.com"),         QStringLiteral("politico.com"),
          QStringLiteral("huffpost.com"),    QStringLiteral("buzzfeed.com"),       QStringLiteral("usatoday.com")};
}

} // namespace zfeed
