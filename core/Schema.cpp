#include "Schema.hpp"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace zfeed {

const QList<Migration> &migrations() {
  static const QList<Migration> steps = {
      {1,
       {
           QStringLiteral("CREATE TABLE feeds ("
                          " id INTEGER PRIMARY KEY,"
                          " url TEXT NOT NULL UNIQUE,"
                          " title TEXT NOT NULL DEFAULT '',"
                          " site_url TEXT NOT NULL DEFAULT '',"
                          " folder TEXT NOT NULL DEFAULT '',"
                          " interval_min INTEGER NOT NULL DEFAULT 60,"
                          " etag TEXT NOT NULL DEFAULT '',"
                          " last_modified TEXT NOT NULL DEFAULT '',"
                          " last_fetch INTEGER NOT NULL DEFAULT 0,"
                          " next_fetch INTEGER NOT NULL DEFAULT 0,"
                          " fail_count INTEGER NOT NULL DEFAULT 0,"
                          " last_error TEXT NOT NULL DEFAULT '')"),
           QStringLiteral("CREATE TABLE items ("
                          " id INTEGER PRIMARY KEY,"
                          " feed_id INTEGER NOT NULL REFERENCES feeds(id) ON DELETE CASCADE,"
                          " dedupe_key TEXT NOT NULL,"
                          " title TEXT NOT NULL DEFAULT '',"
                          " summary TEXT NOT NULL DEFAULT '',"
                          " content TEXT NOT NULL DEFAULT '',"
                          " author TEXT NOT NULL DEFAULT '',"
                          " link TEXT NOT NULL DEFAULT '',"
                          " domain TEXT NOT NULL DEFAULT '',"
                          " published_at INTEGER NOT NULL DEFAULT 0,"
                          " added_at INTEGER NOT NULL DEFAULT 0,"
                          " is_read INTEGER NOT NULL DEFAULT 0,"
                          " is_starred INTEGER NOT NULL DEFAULT 0,"
                          " force_shown INTEGER NOT NULL DEFAULT 0,"
                          " UNIQUE(feed_id, dedupe_key))"),
           QStringLiteral("CREATE INDEX items_feed_date ON items(feed_id, published_at DESC)"),
           QStringLiteral("CREATE TABLE rules ("
                          " id INTEGER PRIMARY KEY,"
                          " kind TEXT NOT NULL,"
                          " pattern TEXT NOT NULL,"
                          " fields TEXT NOT NULL DEFAULT 'title,summary,author',"
                          " enabled INTEGER NOT NULL DEFAULT 1,"
                          " preset INTEGER NOT NULL DEFAULT 0,"
                          " UNIQUE(kind, pattern))"),
           QStringLiteral("CREATE TABLE item_hidden ("
                          " item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE,"
                          " rule_id INTEGER NOT NULL REFERENCES rules(id) ON DELETE CASCADE,"
                          " PRIMARY KEY (item_id, rule_id))"),
           // Kept after an item is deleted by retention, so it does not come back.
           QStringLiteral("CREATE TABLE seen ("
                          " feed_id INTEGER NOT NULL REFERENCES feeds(id) ON DELETE CASCADE,"
                          " dedupe_key TEXT NOT NULL,"
                          " seen_at INTEGER NOT NULL DEFAULT 0,"
                          " PRIMARY KEY (feed_id, dedupe_key))"),
           QStringLiteral("CREATE TABLE settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
       }},
      {2,
       {
           // A removed feed that still has favorites stays as a hidden row, so
           // those items keep their feed title and remain under Favorites.
           QStringLiteral("ALTER TABLE feeds ADD COLUMN removed INTEGER NOT NULL DEFAULT 0"),
       }},
  };
  return steps;
}

int latestSchemaVersion() {
  const auto &steps = migrations();
  return steps.isEmpty() ? 0 : steps.last().version;
}

int currentSchemaVersion(QSqlDatabase db) {
  QSqlQuery q(db);
  if (!q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' AND name='schema_version'")) ||
      !q.next())
    return 0;
  if (!q.exec(QStringLiteral("SELECT version FROM schema_version")) || !q.next())
    return 0;
  return q.value(0).toInt();
}

bool migrateSchema(QSqlDatabase db, const QList<Migration> &steps, QString *error) {
  auto fail = [&](const QString &msg) {
    if (error)
      *error = msg;
    return false;
  };
  {
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)")))
      return fail(QStringLiteral("cannot create schema_version: %1").arg(q.lastError().text()));
  }
  const int current = currentSchemaVersion(db);
  const int latest = steps.isEmpty() ? 0 : steps.last().version;
  if (current > latest)
    return fail(QStringLiteral("database schema version %1 is newer than this build supports (%2)")
                    .arg(current)
                    .arg(latest));
  for (const Migration &m : steps) {
    if (m.version <= current)
      continue;
    if (!db.transaction())
      return fail(QStringLiteral("cannot start migration %1: %2").arg(m.version).arg(db.lastError().text()));
    bool ok = true;
    QString why;
    {
      QSqlQuery q(db);
      for (const QString &sql : m.statements) {
        if (!q.exec(sql)) {
          ok = false;
          why = q.lastError().text();
          break;
        }
      }
      if (ok) {
        ok = q.exec(QStringLiteral("DELETE FROM schema_version")) &&
             q.exec(QStringLiteral("INSERT INTO schema_version (version) VALUES (%1)").arg(m.version));
        if (!ok)
          why = q.lastError().text();
      }
    }
    if (!ok) {
      db.rollback();
      return fail(QStringLiteral("migration %1 failed: %2").arg(m.version).arg(why));
    }
    if (!db.commit())
      return fail(QStringLiteral("cannot commit migration %1: %2").arg(m.version).arg(db.lastError().text()));
  }
  return true;
}

} // namespace zfeed
