#include "Store.hpp"

#include "Rules.hpp"
#include "Schema.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTextDocument>
#include <QUrl>
#include <QUuid>
#include <QVariant>
#include <type_traits>

namespace zfeed {

namespace {
constexpr int kMinIntervalMin = 15;
constexpr qint64 kDay = 24 * 60 * 60;

QString queryError(const QSqlQuery &q) { return q.lastError().text(); }

// Qt stores a null QString as SQL NULL; store empty text instead.
template <typename T, typename = std::enable_if_t<!std::is_convertible_v<T, QString>>>
QVariant sqlValue(const T &v) { return QVariant::fromValue(v); }
QVariant sqlValue(const QString &v) { return v.isNull() ? QStringLiteral("") : v; }

Feed readFeed(const QSqlQuery &q) {
  Feed f;
  f.id = q.value(0).toLongLong();
  f.url = q.value(1).toString();
  f.title = q.value(2).toString();
  f.siteUrl = q.value(3).toString();
  f.folder = q.value(4).toString();
  f.intervalMin = q.value(5).toInt();
  f.etag = q.value(6).toString();
  f.lastModified = q.value(7).toString();
  f.lastFetch = q.value(8).toLongLong();
  f.nextFetch = q.value(9).toLongLong();
  f.failCount = q.value(10).toInt();
  f.lastError = q.value(11).toString();
  return f;
}

const QString kFeedCols = QStringLiteral(
    "id, url, title, site_url, folder, interval_min, etag, last_modified, last_fetch, next_fetch, fail_count, last_error");
} // namespace

QString normalizeFeedUrl(const QString &input) {
  QString s = input.trimmed();
  if (s.isEmpty())
    return {};
  if (s.startsWith(QLatin1String("feed://"), Qt::CaseInsensitive))
    s = QStringLiteral("https://") + s.mid(7);
  if (!s.contains(QLatin1String("://")))
    s = QStringLiteral("https://") + s;
  QUrl u(s, QUrl::StrictMode);
  if (!u.isValid() || u.host().isEmpty())
    return {};
  const QString scheme = u.scheme().toLower();
  if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
    return {};
  u.setScheme(scheme);
  u.setHost(u.host().toLower());
  u.setFragment(QString());
  return u.toString(QUrl::FullyEncoded);
}

QString hostOf(const QString &url) {
  const QUrl u(url.trimmed());
  QString host = u.host(QUrl::EncodeUnicode).toLower();
  if (!host.isEmpty())
    host = QString::fromLatin1(QUrl::toAce(host));
  if (host.endsWith(QLatin1Char('.')))
    host.chop(1);
  return host;
}

QString dedupeKey(const ParsedItem &item) {
  QString basis = item.guid.trimmed();
  if (basis.isEmpty()) {
    QString link = item.link.trimmed();
    const QUrl u(link);
    if (u.isValid() && !u.host().isEmpty()) {
      QUrl n = u;
      n.setHost(n.host().toLower());
      n.setScheme(n.scheme().toLower());
      n.setFragment(QString());
      link = n.toString(QUrl::FullyEncoded);
    }
    basis = link;
  }
  if (basis.isEmpty())
    basis = item.title.trimmed() + QLatin1Char('\n') + QString::number(item.published);
  return QString::fromLatin1(QCryptographicHash::hash(basis.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString plainText(const QString &html) {
  if (!html.contains(QLatin1Char('<')) && !html.contains(QLatin1Char('&')))
    return html.simplified();
  QTextDocument doc;
  doc.setHtml(html);
  return doc.toPlainText().simplified();
}

int backoffSeconds(int failCount, int intervalMin, int retryAfterSec) {
  const qint64 base = qMax(kMinIntervalMin, intervalMin) * 60LL;
  qint64 delay = base;
  for (int i = 0; i < failCount && delay < kDay; ++i)
    delay *= 2;
  delay = qMin<qint64>(delay, kDay);
  if (retryAfterSec > 0)
    delay = qMax<qint64>(delay, qMin<qint64>(retryAfterSec, kDay));
  return static_cast<int>(delay);
}

Store::~Store() { close(); }

QString Store::defaultPath() {
  const QByteArray override = qgetenv("ZFEED_DATA_DIR");
  if (!override.isEmpty())
    return QFile::decodeName(override) + QStringLiteral("/zfeed.db");
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zfeed/zfeed.db");
}

bool Store::open(const QString &path, QString *error) {
  close();
  auto fail = [&](const QString &m) {
    if (error)
      *error = m;
    close();
    return false;
  };
  const bool onDisk = path != QLatin1String(":memory:");
  if (onDisk) {
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir))
      return fail(QStringLiteral("cannot create %1").arg(dir));
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  }
  m_conn = QStringLiteral("zfeed-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
  m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_conn);
  m_db.setDatabaseName(path);
  if (!m_db.open())
    return fail(m_db.lastError().text());
  m_path = path;
  QSqlQuery q(m_db);
  q.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
  if (onDisk) {
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  }

  const int current = currentSchemaVersion(m_db);
  const int latest = latestSchemaVersion();
  if (current > latest)
    return fail(QStringLiteral("The zfeed database uses schema version %1, newer than this version supports (%2).")
                    .arg(current)
                    .arg(latest));
  // Before upgrading an existing database, keep a consistent copy (including
  // WAL contents) named after the schema it is migrating from.
  if (onDisk && current > 0 && current < latest) {
    QString backup = path + QStringLiteral(".pre-schema-%1.bak").arg(current);
    if (QFileInfo::exists(backup))
      backup = path + QStringLiteral(".pre-schema-%1-%2.bak")
                          .arg(current)
                          .arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'hhmmss'Z'")));
    QString quoted = backup;
    quoted.replace(QLatin1Char('\''), QStringLiteral("''"));
    if (!q.exec(QStringLiteral("VACUUM INTO '%1'").arg(quoted)))
      return fail(QStringLiteral("cannot back up the database before upgrading: %1").arg(queryError(q)));
    QFile::setPermissions(backup, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  }
  QString why;
  if (!migrateSchema(m_db, migrations(), &why))
    return fail(why);
  if (onDisk) {
    for (const char *suffix : {"-wal", "-shm"}) {
      const QString p = path + QLatin1String(suffix);
      if (QFileInfo::exists(p))
        QFile::setPermissions(p, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
  }
  return true;
}

void Store::close() {
  if (m_conn.isEmpty())
    return;
  if (m_db.isOpen())
    m_db.close();
  m_db = QSqlDatabase();
  QSqlDatabase::removeDatabase(m_conn);
  m_conn.clear();
}

int Store::schemaVersion() const { return currentSchemaVersion(m_db); }

qint64 Store::addFeed(const QString &url, const QString &title, const QString &folder, QString *error) {
  const QString normalized = normalizeFeedUrl(url);
  if (normalized.isEmpty()) {
    if (error)
      *error = QStringLiteral("Enter an http or https feed address.");
    return 0;
  }
  if (const qint64 existing = feedIdForUrl(normalized)) {
    QSqlQuery removed(m_db);
    removed.prepare(QStringLiteral("SELECT removed FROM feeds WHERE id = ?"));
    removed.addBindValue(sqlValue(existing));
    if (removed.exec() && removed.next() && removed.value(0).toInt() != 0) {
      // Bring back a removed feed together with the favorites it kept.
      QSqlQuery restore(m_db);
      restore.prepare(QStringLiteral("UPDATE feeds SET removed = 0, folder = ? WHERE id = ?"));
      restore.addBindValue(sqlValue(folder.trimmed()));
      restore.addBindValue(sqlValue(existing));
      restore.exec();
      return existing;
    }
    if (error)
      *error = QStringLiteral("That feed is already in the list.");
    return existing;
  }
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("INSERT INTO feeds(url, title, folder) VALUES (?, ?, ?)"));
  q.addBindValue(sqlValue(normalized));
  q.addBindValue(sqlValue(title.trimmed()));
  q.addBindValue(sqlValue(folder.trimmed()));
  if (!q.exec()) {
    if (error)
      *error = queryError(q);
    return 0;
  }
  return q.lastInsertId().toLongLong();
}

bool Store::removeFeed(qint64 id, QString *error) {
  QSqlQuery q(m_db);
  // Favorites survive feed removal: they stay under Favorites, attached to a
  // hidden feed row. Other items of the feed are deleted with it.
  if (!m_db.transaction()) {
    if (error)
      *error = m_db.lastError().text();
    return false;
  }
  q.prepare(QStringLiteral("SELECT COUNT(*) FROM items WHERE feed_id = ? AND is_starred = 1"));
  q.addBindValue(sqlValue(id));
  const bool hasFavorites = q.exec() && q.next() && q.value(0).toInt() > 0;
  bool ok = true;
  if (hasFavorites) {
    q.prepare(QStringLiteral("DELETE FROM items WHERE feed_id = ? AND is_starred = 0"));
    q.addBindValue(sqlValue(id));
    ok = q.exec();
    if (ok) {
      q.prepare(QStringLiteral("UPDATE feeds SET removed = 1 WHERE id = ?"));
      q.addBindValue(sqlValue(id));
      ok = q.exec();
    }
  } else {
    q.prepare(QStringLiteral("DELETE FROM feeds WHERE id = ?"));
    q.addBindValue(sqlValue(id));
    ok = q.exec();
  }
  if (!ok) {
    if (error)
      *error = queryError(q);
    m_db.rollback();
    return false;
  }
  return m_db.commit();
}

bool Store::renameFeed(qint64 id, const QString &title, QString *error) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE feeds SET title = ? WHERE id = ?"));
  q.addBindValue(sqlValue(title.trimmed()));
  q.addBindValue(sqlValue(id));
  if (!q.exec()) {
    if (error)
      *error = queryError(q);
    return false;
  }
  return true;
}

bool Store::setFeedInterval(qint64 id, int minutes, QString *error) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE feeds SET interval_min = ? WHERE id = ?"));
  q.addBindValue(sqlValue(qMax(kMinIntervalMin, minutes)));
  q.addBindValue(sqlValue(id));
  if (!q.exec()) {
    if (error)
      *error = queryError(q);
    return false;
  }
  return true;
}

QList<Feed> Store::feeds() const {
  QList<Feed> out;
  QSqlQuery q(m_db);
  if (q.exec(QStringLiteral("SELECT %1 FROM feeds WHERE removed = 0 ORDER BY folder COLLATE NOCASE, "
                            "CASE WHEN title = '' THEN url ELSE title END COLLATE NOCASE")
                 .arg(kFeedCols))) {
    while (q.next())
      out << readFeed(q);
  }
  return out;
}

bool Store::feed(qint64 id, Feed *out) const {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("SELECT %1 FROM feeds WHERE id = ?").arg(kFeedCols));
  q.addBindValue(sqlValue(id));
  if (!q.exec() || !q.next())
    return false;
  *out = readFeed(q);
  return true;
}

qint64 Store::feedIdForUrl(const QString &url) const {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("SELECT id FROM feeds WHERE url = ?"));
  q.addBindValue(sqlValue(normalizeFeedUrl(url)));
  if (q.exec() && q.next())
    return q.value(0).toLongLong();
  return 0;
}

bool Store::updateFeedMeta(qint64 id, const QString &title, const QString &siteUrl) {
  QSqlQuery q(m_db);
  // Keep a title the user typed; fill it in from the feed otherwise.
  q.prepare(QStringLiteral("UPDATE feeds SET title = CASE WHEN title = '' THEN ? ELSE title END, site_url = ? WHERE id = ?"));
  q.addBindValue(sqlValue(title.trimmed()));
  q.addBindValue(sqlValue(siteUrl.trimmed()));
  q.addBindValue(sqlValue(id));
  return q.exec();
}

bool Store::recordFetchSuccess(qint64 id, const QString &etag, const QString &lastModified, qint64 now) {
  Feed f;
  if (!feed(id, &f))
    return false;
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE feeds SET etag = ?, last_modified = ?, last_fetch = ?, next_fetch = ?, "
                           "fail_count = 0, last_error = '' WHERE id = ?"));
  q.addBindValue(sqlValue(etag));
  q.addBindValue(sqlValue(lastModified));
  q.addBindValue(sqlValue(now));
  q.addBindValue(sqlValue(now + qMax(kMinIntervalMin, f.intervalMin) * 60LL));
  q.addBindValue(sqlValue(id));
  return q.exec();
}

bool Store::recordFetchFailure(qint64 id, const QString &error, qint64 now, int retryAfterSec) {
  Feed f;
  if (!feed(id, &f))
    return false;
  const int fails = f.failCount + 1;
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE feeds SET last_fetch = ?, next_fetch = ?, fail_count = ?, last_error = ? WHERE id = ?"));
  q.addBindValue(sqlValue(now));
  q.addBindValue(sqlValue(now + backoffSeconds(fails, f.intervalMin, retryAfterSec)));
  q.addBindValue(sqlValue(fails));
  q.addBindValue(sqlValue(error));
  q.addBindValue(sqlValue(id));
  return q.exec();
}

bool Store::scheduleNow(qint64 id) {
  QSqlQuery q(m_db);
  if (id > 0) {
    q.prepare(QStringLiteral("UPDATE feeds SET next_fetch = 0 WHERE id = ?"));
    q.addBindValue(sqlValue(id));
  } else {
    q.prepare(QStringLiteral("UPDATE feeds SET next_fetch = 0"));
  }
  return q.exec();
}

int Store::storeItems(qint64 feedId, const QList<ParsedItem> &items, qint64 now, int *hiddenNew) {
  int added = 0;
  int hidden = 0;
  const QList<Rule> active = rules();
  m_db.transaction();
  for (const ParsedItem &p : items) {
    const QString key = dedupeKey(p);
    QSqlQuery seen(m_db);
    seen.prepare(QStringLiteral("SELECT 1 FROM seen WHERE feed_id = ? AND dedupe_key = ?"));
    seen.addBindValue(sqlValue(feedId));
    seen.addBindValue(sqlValue(key));
    const bool wasSeen = seen.exec() && seen.next();

    QSqlQuery find(m_db);
    find.prepare(QStringLiteral("SELECT id FROM items WHERE feed_id = ? AND dedupe_key = ?"));
    find.addBindValue(sqlValue(feedId));
    find.addBindValue(sqlValue(key));
    const bool exists = find.exec() && find.next();
    if (exists) {
      // Refresh the text, keep read/star/force-shown state.
      QSqlQuery up(m_db);
      up.prepare(QStringLiteral("UPDATE items SET title = ?, summary = ?, content = ?, author = ?, link = ?, domain = ? "
                                "WHERE id = ?"));
      up.addBindValue(sqlValue(p.title.trimmed()));
      up.addBindValue(sqlValue(p.summary));
      up.addBindValue(sqlValue(p.content));
      up.addBindValue(sqlValue(p.author.trimmed()));
      up.addBindValue(sqlValue(p.link.trimmed()));
      up.addBindValue(sqlValue(hostOf(p.link)));
      up.addBindValue(sqlValue(find.value(0).toLongLong()));
      up.exec();
      continue;
    }
    if (wasSeen)
      continue; // deleted by retention earlier; don't bring it back
    QSqlQuery ins(m_db);
    ins.prepare(QStringLiteral(
        "INSERT INTO items(feed_id, dedupe_key, title, summary, content, author, link, domain, published_at, added_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    ins.addBindValue(sqlValue(feedId));
    ins.addBindValue(sqlValue(key));
    ins.addBindValue(sqlValue(p.title.trimmed()));
    ins.addBindValue(sqlValue(p.summary));
    ins.addBindValue(sqlValue(p.content));
    ins.addBindValue(sqlValue(p.author.trimmed()));
    ins.addBindValue(sqlValue(p.link.trimmed()));
    ins.addBindValue(sqlValue(hostOf(p.link)));
    ins.addBindValue(sqlValue(p.published > 0 ? p.published : now));
    ins.addBindValue(sqlValue(now));
    if (!ins.exec())
      continue;
    ++added;
    const qint64 itemId = ins.lastInsertId().toLongLong();
    QSqlQuery mark(m_db);
    mark.prepare(QStringLiteral("INSERT OR IGNORE INTO seen(feed_id, dedupe_key, seen_at) VALUES (?, ?, ?)"));
    mark.addBindValue(sqlValue(feedId));
    mark.addBindValue(sqlValue(key));
    mark.addBindValue(sqlValue(now));
    mark.exec();
    if (hideItem(m_db, itemId, active))
      ++hidden;
  }
  m_db.commit();
  if (hiddenNew)
    *hiddenNew = hidden;
  return added;
}

namespace {
const QString kItemSelect = QStringLiteral(
    "SELECT i.id, i.feed_id, CASE WHEN f.title = '' THEN f.url ELSE f.title END, i.title, i.summary, i.content, "
    "i.author, i.link, i.domain, i.published_at, i.added_at, i.is_read, i.is_starred, i.force_shown, "
    "(SELECT group_concat(r.pattern, ', ') FROM item_hidden h JOIN rules r ON r.id = h.rule_id WHERE h.item_id = i.id) "
    "FROM items i JOIN feeds f ON f.id = i.feed_id ");

Item readItem(const QSqlQuery &q) {
  Item it;
  it.id = q.value(0).toLongLong();
  it.feedId = q.value(1).toLongLong();
  it.feedTitle = q.value(2).toString();
  it.title = q.value(3).toString();
  it.summary = q.value(4).toString();
  it.content = q.value(5).toString();
  it.author = q.value(6).toString();
  it.link = q.value(7).toString();
  it.domain = q.value(8).toString();
  it.publishedAt = q.value(9).toLongLong();
  it.addedAt = q.value(10).toLongLong();
  it.read = q.value(11).toInt() != 0;
  it.starred = q.value(12).toInt() != 0;
  it.forceShown = q.value(13).toInt() != 0;
  it.hiddenBy = q.value(14).toString();
  it.hidden = !it.hiddenBy.isEmpty() && !it.forceShown;
  return it;
}

const QString kNotHidden = QStringLiteral(
    " AND (i.force_shown = 1 OR NOT EXISTS (SELECT 1 FROM item_hidden h WHERE h.item_id = i.id)) ");
const QString kIsHidden = QStringLiteral(
    " AND i.force_shown = 0 AND EXISTS (SELECT 1 FROM item_hidden h WHERE h.item_id = i.id) ");
} // namespace

QList<Item> Store::items(ItemFilter filter, qint64 feedId, const QString &folder) const {
  QList<Item> out;
  QString sql = kItemSelect + QStringLiteral(" WHERE 1 = 1 ");
  if (filter == ItemFilter::Hidden)
    sql += kIsHidden;
  else
    sql += kNotHidden;
  if (filter == ItemFilter::Unread)
    sql += QStringLiteral(" AND i.is_read = 0 ");
  if (filter == ItemFilter::Favorites)
    sql += QStringLiteral(" AND i.is_starred = 1 ");
  if (feedId > 0)
    sql += QStringLiteral(" AND i.feed_id = :feed ");
  else if (!folder.isEmpty())
    sql += QStringLiteral(" AND f.folder = :folder ");
  sql += QStringLiteral(" ORDER BY i.published_at DESC, i.id DESC");
  QSqlQuery q(m_db);
  q.prepare(sql);
  if (feedId > 0)
    q.bindValue(QStringLiteral(":feed"), sqlValue(feedId));
  else if (!folder.isEmpty())
    q.bindValue(QStringLiteral(":folder"), sqlValue(folder));
  if (q.exec()) {
    while (q.next())
      out << readItem(q);
  }
  return out;
}

bool Store::item(qint64 id, Item *out) const {
  QSqlQuery q(m_db);
  q.prepare(kItemSelect + QStringLiteral(" WHERE i.id = ?"));
  q.addBindValue(sqlValue(id));
  if (!q.exec() || !q.next())
    return false;
  *out = readItem(q);
  return true;
}

bool Store::setRead(qint64 id, bool read) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE items SET is_read = ? WHERE id = ?"));
  q.addBindValue(sqlValue(read ? 1 : 0));
  q.addBindValue(sqlValue(id));
  return q.exec();
}

int Store::markAllRead(qint64 feedId, const QString &folder) {
  QString sql = QStringLiteral("UPDATE items SET is_read = 1 WHERE is_read = 0");
  if (feedId > 0)
    sql += QStringLiteral(" AND feed_id = :feed");
  else if (!folder.isEmpty())
    sql += QStringLiteral(" AND feed_id IN (SELECT id FROM feeds WHERE folder = :folder)");
  QSqlQuery q(m_db);
  q.prepare(sql);
  if (feedId > 0)
    q.bindValue(QStringLiteral(":feed"), sqlValue(feedId));
  else if (!folder.isEmpty())
    q.bindValue(QStringLiteral(":folder"), sqlValue(folder));
  if (!q.exec())
    return 0;
  return q.numRowsAffected();
}

bool Store::setStarred(qint64 id, bool starred) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE items SET is_starred = ? WHERE id = ?"));
  q.addBindValue(sqlValue(starred ? 1 : 0));
  q.addBindValue(sqlValue(id));
  if (!q.exec())
    return false;
  if (!starred) {
    // A removed feed whose last favorite was cleared has nothing left to keep.
    QSqlQuery cleanup(m_db);
    cleanup.prepare(QStringLiteral("DELETE FROM feeds WHERE removed = 1 AND NOT EXISTS "
                                   "(SELECT 1 FROM items WHERE items.feed_id = feeds.id AND is_starred = 1)"));
    cleanup.exec();
  }
  return true;
}

int Store::favoriteCount() const {
  // Favorites hidden by mute rules are not counted, like the other lists.
  QSqlQuery q(m_db);
  if (q.exec(QStringLiteral("SELECT COUNT(*) FROM items i WHERE i.is_starred = 1 ") + kNotHidden) && q.next())
    return q.value(0).toInt();
  return 0;
}

bool Store::setForceShown(qint64 id, bool shown) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE items SET force_shown = ? WHERE id = ?"));
  q.addBindValue(sqlValue(shown ? 1 : 0));
  q.addBindValue(sqlValue(id));
  return q.exec();
}

int Store::unreadCount(qint64 feedId, const QString &folder) const {
  QString sql = QStringLiteral("SELECT COUNT(*) FROM items i JOIN feeds f ON f.id = i.feed_id WHERE i.is_read = 0 ") +
                kNotHidden;
  if (feedId > 0)
    sql += QStringLiteral(" AND i.feed_id = :feed");
  else if (!folder.isEmpty())
    sql += QStringLiteral(" AND f.folder = :folder");
  QSqlQuery q(m_db);
  q.prepare(sql);
  if (feedId > 0)
    q.bindValue(QStringLiteral(":feed"), sqlValue(feedId));
  else if (!folder.isEmpty())
    q.bindValue(QStringLiteral(":folder"), sqlValue(folder));
  return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

int Store::hiddenCount() const {
  QSqlQuery q(m_db);
  if (q.exec(QStringLiteral("SELECT COUNT(*) FROM items i WHERE 1 = 1 ") + kIsHidden) && q.next())
    return q.value(0).toInt();
  return 0;
}

int Store::applyRetention(qint64 now) {
  // Read and hidden items go after 90 days, unread items after 180 days;
  // starred items stay. The seen table remembers deleted items.
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral(
      "DELETE FROM items WHERE is_starred = 0 AND ("
      " ((is_read = 1 OR (force_shown = 0 AND EXISTS (SELECT 1 FROM item_hidden h WHERE h.item_id = items.id)))"
      "   AND added_at < :d90)"
      " OR added_at < :d180)"));
  q.bindValue(QStringLiteral(":d90"), sqlValue(now - 90 * kDay));
  q.bindValue(QStringLiteral(":d180"), sqlValue(now - 180 * kDay));
  if (!q.exec())
    return 0;
  return q.numRowsAffected();
}

QList<Rule> Store::rules() const {
  QList<Rule> out;
  QSqlQuery q(m_db);
  if (q.exec(QStringLiteral("SELECT id, kind, pattern, enabled, preset FROM rules ORDER BY kind, pattern COLLATE NOCASE"))) {
    while (q.next()) {
      Rule r;
      r.id = q.value(0).toLongLong();
      r.kind = q.value(1).toString();
      r.pattern = q.value(2).toString();
      r.enabled = q.value(3).toInt() != 0;
      r.preset = q.value(4).toInt() != 0;
      out << r;
    }
  }
  return out;
}

qint64 Store::addRule(const QString &kind, const QString &pattern, bool preset, QString *error) {
  QString p = pattern.simplified();
  if (kind == QLatin1String("domain"))
    p = normalizeDomain(p);
  if (p.isEmpty() || (kind != QLatin1String("keyword") && kind != QLatin1String("phrase") && kind != QLatin1String("domain"))) {
    if (error)
      *error = QStringLiteral("Enter a word, a phrase, or a domain.");
    return 0;
  }
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("INSERT OR IGNORE INTO rules(kind, pattern, preset) VALUES (?, ?, ?)"));
  q.addBindValue(sqlValue(kind == QLatin1String("keyword") && p.contains(QLatin1Char(' ')) ? QStringLiteral("phrase") : kind));
  q.addBindValue(sqlValue(p));
  q.addBindValue(sqlValue(preset ? 1 : 0));
  if (!q.exec()) {
    if (error)
      *error = queryError(q);
    return 0;
  }
  recomputeHidden();
  QSqlQuery id(m_db);
  id.prepare(QStringLiteral("SELECT id FROM rules WHERE kind = ? AND pattern = ?"));
  id.addBindValue(sqlValue(kind == QLatin1String("keyword") && p.contains(QLatin1Char(' ')) ? QStringLiteral("phrase") : kind));
  id.addBindValue(sqlValue(p));
  return id.exec() && id.next() ? id.value(0).toLongLong() : 0;
}

bool Store::removeRule(qint64 id) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("DELETE FROM rules WHERE id = ?"));
  q.addBindValue(sqlValue(id));
  const bool ok = q.exec();
  recomputeHidden();
  return ok;
}

bool Store::setRuleEnabled(qint64 id, bool enabled) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("UPDATE rules SET enabled = ? WHERE id = ?"));
  q.addBindValue(sqlValue(enabled ? 1 : 0));
  q.addBindValue(sqlValue(id));
  const bool ok = q.exec();
  recomputeHidden();
  return ok;
}

void Store::recomputeHidden() {
  const QList<Rule> active = rules();
  m_db.transaction();
  QSqlQuery clear(m_db);
  clear.exec(QStringLiteral("DELETE FROM item_hidden"));
  QSqlQuery q(m_db);
  QList<qint64> ids;
  if (q.exec(QStringLiteral("SELECT id FROM items"))) {
    while (q.next())
      ids << q.value(0).toLongLong();
  }
  for (qint64 id : ids)
    hideItem(m_db, id, active);
  m_db.commit();
}

QString Store::setting(const QString &key, const QString &fallback) const {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("SELECT value FROM settings WHERE key = ?"));
  q.addBindValue(sqlValue(key));
  if (q.exec() && q.next())
    return q.value(0).toString();
  return fallback;
}

bool Store::setSetting(const QString &key, const QString &value) {
  QSqlQuery q(m_db);
  q.prepare(QStringLiteral("INSERT INTO settings(key, value) VALUES (?, ?) "
                           "ON CONFLICT(key) DO UPDATE SET value = excluded.value"));
  q.addBindValue(sqlValue(key));
  q.addBindValue(sqlValue(value));
  return q.exec();
}

} // namespace zfeed
