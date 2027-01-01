#pragma once

#include <QDateTime>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace zfeed {

struct Feed {
  qint64 id = 0;
  QString url;
  QString title;
  QString siteUrl;
  QString folder;
  int intervalMin = 60;
  QString etag;
  QString lastModified;
  qint64 lastFetch = 0;
  qint64 nextFetch = 0;
  int failCount = 0;
  QString lastError;
};

// One entry as parsed from a feed, before it is stored.
struct ParsedItem {
  QString guid;
  QString title;
  QString summary;
  QString content;
  QString author;
  QString link;
  qint64 published = 0; // seconds since epoch, 0 if unknown
};

struct ParsedFeed {
  QString title;
  QString siteUrl;
  QList<ParsedItem> items;
};

struct Item {
  qint64 id = 0;
  qint64 feedId = 0;
  QString feedTitle;
  QString title;
  QString summary;
  QString content;
  QString author;
  QString link;
  QString domain;
  qint64 publishedAt = 0;
  qint64 addedAt = 0;
  bool read = false;
  bool starred = false;
  bool forceShown = false;
  bool hidden = false;
  QString hiddenBy; // patterns of the rules that hide it
};

struct Rule {
  qint64 id = 0;
  QString kind; // keyword | phrase | domain
  QString pattern;
  bool enabled = true;
  bool preset = false;
};

enum class ItemFilter { All, Unread, Hidden, Favorites };

class Store {
public:
  Store() = default;
  ~Store();
  Store(const Store &) = delete;
  Store &operator=(const Store &) = delete;

  static QString defaultPath();
  bool open(const QString &path, QString *error = nullptr);
  void close();
  bool isOpen() const { return m_db.isOpen(); }
  QString path() const { return m_path; }
  int schemaVersion() const;

  // Feeds
  qint64 addFeed(const QString &url, const QString &title = QString(), const QString &folder = QString(),
                 QString *error = nullptr);
  bool removeFeed(qint64 id, QString *error = nullptr);
  bool renameFeed(qint64 id, const QString &title, QString *error = nullptr);
  bool setFeedInterval(qint64 id, int minutes, QString *error = nullptr);
  QList<Feed> feeds() const;
  bool feed(qint64 id, Feed *out) const;
  qint64 feedIdForUrl(const QString &url) const;
  bool updateFeedMeta(qint64 id, const QString &title, const QString &siteUrl);
  bool recordFetchSuccess(qint64 id, const QString &etag, const QString &lastModified, qint64 now);
  bool recordFetchFailure(qint64 id, const QString &error, qint64 now, int retryAfterSec = 0);
  bool scheduleNow(qint64 id); // manual refresh ignores next_fetch

  // Items. Returns the number of new items stored.
  int storeItems(qint64 feedId, const QList<ParsedItem> &items, qint64 now, int *hiddenNew = nullptr);
  QList<Item> items(ItemFilter filter, qint64 feedId = 0, const QString &folder = QString()) const;
  bool item(qint64 id, Item *out) const;
  bool setRead(qint64 id, bool read);
  bool setStarred(qint64 id, bool starred);
  int favoriteCount() const;
  int markAllRead(qint64 feedId = 0, const QString &folder = QString());
  bool setForceShown(qint64 id, bool shown);
  int unreadCount(qint64 feedId = 0, const QString &folder = QString()) const;
  int hiddenCount() const;
  int applyRetention(qint64 now);

  // Rules
  QList<Rule> rules() const;
  qint64 addRule(const QString &kind, const QString &pattern, bool preset = false, QString *error = nullptr);
  bool removeRule(qint64 id);
  bool setRuleEnabled(qint64 id, bool enabled);
  void recomputeHidden();

  // Settings
  QString setting(const QString &key, const QString &fallback = QString()) const;
  bool setSetting(const QString &key, const QString &value);

private:
  QSqlDatabase m_db;
  QString m_conn;
  QString m_path;
};

// Helpers shared with the fetcher and tests.
QString normalizeFeedUrl(const QString &input);
QString dedupeKey(const ParsedItem &item);
QString hostOf(const QString &url);
QString plainText(const QString &html);
int backoffSeconds(int failCount, int intervalMin, int retryAfterSec);

} // namespace zfeed
