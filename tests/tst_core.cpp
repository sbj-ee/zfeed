#include "FeedParser.hpp"
#include "Schema.hpp"
#include "Rules.hpp"
#include "Store.hpp"
#include "HtmlSanitizer.hpp"

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace zfeed;

namespace {
QByteArray rss(const QByteArray &items) {
  return "<?xml version=\"1.0\"?><rss version=\"2.0\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
         "xmlns:content=\"http://purl.org/rss/1.0/modules/content/\"><channel><title>Example Feed</title>"
         "<link>https://example.com/</link>" + items + "</channel></rss>";
}
} // namespace

class TstCore : public QObject {
  Q_OBJECT
private slots:
  void parseRss() {
    ParsedFeed f;
    QString err;
    QVERIFY2(parseFeed(rss("<item><title>Router &amp; switch</title><link>https://example.com/a</link>"
                           "<guid>a1</guid><description>&lt;p&gt;Hello&lt;/p&gt;</description>"
                           "<dc:creator>Ann</dc:creator><pubDate>Wed, 30 Dec 2026 22:45:00 +0000</pubDate></item>"),
                       &f, &err),
             qPrintable(err));
    QCOMPARE(f.title, QStringLiteral("Example Feed"));
    QCOMPARE(f.items.size(), 1);
    QCOMPARE(f.items[0].title, QStringLiteral("Router & switch"));
    QCOMPARE(plainText(f.items[0].title), QStringLiteral("Router & switch"));
    QCOMPARE(f.items[0].guid, QStringLiteral("a1"));
    QCOMPARE(f.items[0].author, QStringLiteral("Ann"));
    QCOMPARE(f.items[0].published, QDateTime(QDate(2026, 12, 30), QTime(22, 45), QTimeZone::utc()).toSecsSinceEpoch());
  }

  void parseAtom() {
    ParsedFeed f;
    QString err;
    const QByteArray atom =
        "<feed xmlns=\"http://www.w3.org/2005/Atom\"><title>Atom Example</title>"
        "<link rel=\"alternate\" href=\"https://example.org/\"/>"
        "<entry><title>Entry one</title><id>tag:example.org,2026:1</id>"
        "<link rel=\"alternate\" href=\"https://example.org/1\"/>"
        "<author><name>Bob</name></author><summary>Summary text</summary>"
        "<content type=\"html\">&lt;p&gt;Body&lt;/p&gt;</content>"
        "<updated>2026-12-15T21:04:00Z</updated></entry></feed>";
    QVERIFY2(parseFeed(atom, &f, &err), qPrintable(err));
    QCOMPARE(f.title, QStringLiteral("Atom Example"));
    QCOMPARE(f.siteUrl, QStringLiteral("https://example.org/"));
    QCOMPARE(f.items.size(), 1);
    QCOMPARE(f.items[0].link, QStringLiteral("https://example.org/1"));
    QCOMPARE(f.items[0].guid, QStringLiteral("tag:example.org,2026:1"));
    QCOMPARE(f.items[0].author, QStringLiteral("Bob"));
    QVERIFY(f.items[0].content.contains(QStringLiteral("<p>Body</p>")));
    QVERIFY(f.items[0].published > 0);
  }

  void parseRdfAndRejectJunk() {
    ParsedFeed f;
    QVERIFY(parseFeed("<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\" "
                      "xmlns=\"http://purl.org/rss/1.0/\"><channel><title>RDF</title></channel>"
                      "<item rdf:about=\"https://example.com/r\"><title>R</title>"
                      "<link>https://example.com/r</link></item></rdf:RDF>",
                      &f));
    QCOMPARE(f.items.size(), 1);
    QCOMPARE(f.items[0].guid, QStringLiteral("https://example.com/r"));
    QString err;
    QVERIFY(!parseFeed("<html><body>not a feed</body></html>", &f, &err));
    QVERIFY(!err.isEmpty());
    QVERIFY(!parseFeed("<rss><channel><item>", &f, &err));
    QVERIFY(!parseFeed("<!DOCTYPE rss [<!ENTITY x \"y\">]><rss><channel/></rss>", &f, &err));
    QVERIFY(err.contains(QStringLiteral("document type")));
  }

  void dates() {
    QVERIFY(parseFeedDate(QStringLiteral("2026-12-21 21:31:42.0")) > 0);
    QCOMPARE(parseFeedDate(QStringLiteral("2026-12-21 21:31:42.0")),
             parseFeedDate(QStringLiteral("2026-12-21T21:31:42Z")));
    QVERIFY(parseFeedDate(QStringLiteral("Thu, 31 Dec 2026 19:48:02 -0500")) > 0);
    QCOMPARE(parseFeedDate(QStringLiteral("nonsense")), 0);
  }

  void opml() {
    const QByteArray doc =
        "<?xml version=\"1.0\"?><opml version=\"2.0\"><head><title>Subs</title></head><body>"
        "<outline text=\"Networking\"><outline text=\"APNIC\" xmlUrl=\"https://example.com/apnic.xml\"/>"
        "<outline text=\"Sub\"><outline title=\"Deep\" xmlUrl=\"https://example.com/deep.xml\"/></outline></outline>"
        "<outline text=\"Top\" xmlUrl=\"https://example.org/feed\"/>"
        "<outline text=\"Bad\" xmlUrl=\"file:///etc/passwd\"/>"
        "</body></opml>";
    QList<OpmlFeed> feeds;
    QString err;
    QVERIFY2(parseOpml(doc, &feeds, &err), qPrintable(err));
    QCOMPARE(feeds.size(), 4);
    QCOMPARE(feeds[0].folder, QStringLiteral("Networking"));
    QCOMPARE(feeds[1].folder, QStringLiteral("Networking/Sub"));
    QCOMPARE(feeds[1].title, QStringLiteral("Deep"));
    QVERIFY(feeds[2].folder.isEmpty());
    QVERIFY(normalizeFeedUrl(feeds[3].url).isEmpty());
    QVERIFY(!parseOpml("<html/>", &feeds, &err));
  }

  void storeDedupeAndReadState() {
    QTemporaryDir dir;
    Store s;
    QString err;
    QVERIFY2(s.open(dir.filePath("zfeed.db"), &err), qPrintable(err));
    QCOMPARE(s.schemaVersion(), latestSchemaVersion());
    const qint64 feed = s.addFeed("example.com/feed.xml");
    QVERIFY(feed > 0);
    QCOMPARE(s.feedIdForUrl("https://EXAMPLE.com/feed.xml"), feed);
    QString dupErr;
    s.addFeed("https://example.com/feed.xml", {}, {}, &dupErr);
    QVERIFY(!dupErr.isEmpty());
    QCOMPARE(s.feeds().size(), 1);

    ParsedItem a;
    a.guid = "g1";
    a.title = "First";
    a.link = "https://example.com/1";
    ParsedItem b;
    b.link = "https://example.com/2";
    b.title = "Second";
    QCOMPARE(s.storeItems(feed, {a, b}, 1000), 2);
    auto items = s.items(ItemFilter::All);
    QCOMPARE(items.size(), 2);
    const qint64 first = items[1].id; // newest first; equal dates keep insertion order by id desc
    s.setRead(first, true);
    a.title = "First updated";
    QCOMPARE(s.storeItems(feed, {a, b}, 2000), 0);
    Item it;
    QVERIFY(s.item(first, &it));
    QVERIFY(it.read);
    QCOMPARE(it.title, QStringLiteral("First updated"));
    QCOMPARE(s.unreadCount(), 1);
    s.markAllRead();
    QCOMPARE(s.unreadCount(), 0);
  }

  void muteRulesAndHiddenKept() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed");
    ParsedItem a;
    a.guid = "1";
    a.title = "Election results tonight";
    ParsedItem b;
    b.guid = "2";
    b.title = "Selection of BGP tools";
    ParsedItem c;
    c.guid = "3";
    c.title = "Weekly digest";
    c.summary = "Includes the election, briefly.";
    ParsedItem d;
    d.guid = "4";
    d.title = "Link roundup";
    d.link = "https://www.nytimes.com/2026/12/31/x.html";
    ParsedItem e;
    e.guid = "5";
    e.title = "Lookalike";
    e.link = "https://nytimes.com.example.org/x";
    s.storeItems(feed, {a, b, c, d, e}, 1000);
    s.addRule("keyword", "election");
    QCOMPARE(s.hiddenCount(), 2); // whole word only: "Selection" does not match
    const qint64 domain = s.addRule("domain", "nytimes.com");
    QVERIFY(domain > 0);
    QCOMPARE(s.hiddenCount(), 3);
    QCOMPARE(s.items(ItemFilter::All).size(), 2);
    const auto hidden = s.items(ItemFilter::Hidden);
    QCOMPARE(hidden.size(), 3);
    QVERIFY(!hidden[0].hiddenBy.isEmpty());
    QCOMPARE(s.unreadCount(), 2);

    // Removing the keyword rule restores its items; hidden items were kept.
    for (const Rule &r : s.rules())
      if (r.kind != "domain")
        s.removeRule(r.id);
    QCOMPARE(s.hiddenCount(), 1);
    s.setRuleEnabled(domain, false);
    QCOMPARE(s.hiddenCount(), 0);
    s.setRuleEnabled(domain, true);
    const qint64 shown = s.items(ItemFilter::Hidden)[0].id;
    s.setForceShown(shown, true);
    QCOMPARE(s.hiddenCount(), 0);
    QCOMPARE(s.items(ItemFilter::All).size(), 5);
  }

  void domainMatching() {
    QVERIFY(domainMatches("nytimes.com", "nytimes.com"));
    QVERIFY(domainMatches("www.nytimes.com", "nytimes.com"));
    QVERIFY(!domainMatches("nytimes.com.example.org", "nytimes.com"));
    QVERIFY(!domainMatches("notnytimes.com", "nytimes.com"));
    QCOMPARE(normalizeDomain("https://WWW.Example.COM/path"), QStringLiteral("www.example.com"));
    QCOMPARE(normalizeDomain("*.example.com"), QStringLiteral("example.com"));
    QVERIFY(normalizeDomain("nodots").isEmpty());
    QVERIFY(newsPresetDomains().contains(QStringLiteral("reuters.com")));
  }

  void retentionAndSeen() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed");
    ParsedItem a;
    a.guid = "old-read";
    a.title = "Old read";
    ParsedItem b;
    b.guid = "old-unread";
    b.title = "Old unread";
    const qint64 now = 20000000;
    s.storeItems(feed, {a, b}, now - 100 * 24 * 3600);
    for (const Item &it : s.items(ItemFilter::All))
      if (it.title == "Old read")
        s.setRead(it.id, true);
    QCOMPARE(s.applyRetention(now), 1);
    QCOMPARE(s.items(ItemFilter::All).size(), 1);
    // The deleted item does not come back on the next refresh.
    QCOMPARE(s.storeItems(feed, {a, b}, now), 0);
    QCOMPARE(s.items(ItemFilter::All).size(), 1);
    QCOMPARE(s.applyRetention(now + 100 * 24 * 3600), 1);
    QCOMPARE(s.items(ItemFilter::All).size(), 0);
  }

  void backoff() {
    QCOMPARE(backoffSeconds(1, 60, 0), 2 * 3600);
    QCOMPARE(backoffSeconds(2, 60, 0), 4 * 3600);
    QCOMPARE(backoffSeconds(10, 60, 0), 24 * 3600);
    QCOMPARE(backoffSeconds(1, 60, 5 * 3600), 5 * 3600);
    QCOMPARE(backoffSeconds(1, 60, 3 * 24 * 3600), 24 * 3600);
  }

  void migrationBackup() {
    // A schema 0 database file that already has content is not backed up (nothing to upgrade from).
    // Build a database at schema 1, pretend it is older by clearing schema_version? Instead check
    // that reopening keeps data and that a newer schema is refused.
    QTemporaryDir dir;
    const QString path = dir.filePath("zfeed.db");
    {
      Store s;
      QVERIFY(s.open(path));
      s.addFeed("https://example.com/feed");
    }
    {
      Store s;
      QVERIFY(s.open(path));
      QCOMPARE(s.feeds().size(), 1);
    }
    {
      const QString conn = "future";
      {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("UPDATE schema_version SET version = 99"));
        db.close();
      }
      QSqlDatabase::removeDatabase(conn);
      Store s;
      QString err;
      QVERIFY(!s.open(path, &err));
      QVERIFY(err.contains("newer"));
    }
  }


  void favoritesPersistAndSurviveRetention() {
    QTemporaryDir dir;
    const QString path = dir.filePath("zfeed.db");
    qint64 favId = 0;
    qint64 plainId = 0;
    {
      Store s;
      QVERIFY(s.open(path));
      const qint64 feed = s.addFeed("https://example.com/feed");
      ParsedItem a;
      a.guid = "fav";
      a.title = "Favorite old";
      ParsedItem b;
      b.guid = "plain";
      b.title = "Plain old";
      const qint64 now = 20000000;
      s.storeItems(feed, {a, b}, now - 400 * 24 * 3600);
      for (const Item &it : s.items(ItemFilter::All)) {
        if (it.title == "Favorite old")
          favId = it.id;
        else
          plainId = it.id;
      }
      QVERIFY(s.setStarred(favId, true));
      s.setRead(favId, true);
      s.setRead(plainId, true);
      QCOMPARE(s.favoriteCount(), 1);
      QCOMPARE(s.items(ItemFilter::Favorites).size(), 1);
      s.markAllRead();
      Item it;
      QVERIFY(s.item(favId, &it));
      QVERIFY(it.starred);
      QVERIFY(it.read);
      QCOMPARE(s.applyRetention(now), 1);
      QVERIFY(s.item(favId, &it));
      QVERIFY(it.starred);
      QVERIFY(!s.item(plainId, &it));
      QCOMPARE(s.applyRetention(now + 400 * 24 * 3600), 0);
      QVERIFY(s.item(favId, &it));
      QVERIFY(it.starred);
    }
    {
      Store s;
      QVERIFY(s.open(path));
      Item it;
      QVERIFY(s.item(favId, &it));
      QVERIFY(it.starred);
      QCOMPARE(s.favoriteCount(), 1);
    }
  }

  void favoritesSurviveFeedRemoval() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/keep.xml", "Keep Feed");
    const qint64 other = s.addFeed("https://example.org/other.xml", "Other Feed");
    ParsedItem a;
    a.guid = "star";
    a.title = "Starred story";
    ParsedItem b;
    b.guid = "plain";
    b.title = "Plain story";
    s.storeItems(feed, {a, b}, 1000);
    ParsedItem c;
    c.guid = "other";
    c.title = "Other story";
    s.storeItems(other, {c}, 1000);
    qint64 star = 0;
    for (const Item &it : s.items(ItemFilter::All))
      if (it.title == "Starred story")
        star = it.id;
    QVERIFY(s.setStarred(star, true));
    QVERIFY(s.removeFeed(feed));
    QCOMPARE(s.feeds().size(), 1);
    QCOMPARE(s.feeds().first().id, other);
    const auto favs = s.items(ItemFilter::Favorites);
    QCOMPARE(favs.size(), 1);
    QCOMPARE(favs.first().id, star);
    QCOMPARE(favs.first().feedTitle, QStringLiteral("Keep Feed"));
    QCOMPARE(s.favoriteCount(), 1);
    bool plainGone = true;
    for (const Item &it : s.items(ItemFilter::All))
      if (it.title == "Plain story")
        plainGone = false;
    QVERIFY(plainGone);

    // Adding the same address again restores the feed and its favorite.
    QString err;
    QCOMPARE(s.addFeed("https://example.com/keep.xml", {}, {}, &err), feed);
    QVERIFY(err.isEmpty());
    QCOMPARE(s.feeds().size(), 2);

    // A feed with no favorites is deleted outright.
    QVERIFY(s.removeFeed(other));
    QCOMPARE(s.feedIdForUrl("https://example.org/other.xml"), 0);

    // Clearing the last favorite of a removed feed drops the hidden feed row.
    QVERIFY(s.removeFeed(feed));
    QCOMPARE(s.feeds().size(), 0);
    QVERIFY(s.setStarred(star, false));
    QCOMPARE(s.feedIdForUrl("https://example.com/keep.xml"), 0);
    QCOMPARE(s.favoriteCount(), 0);
  }

  void mutedFavoritesStayHidden() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed");
    ParsedItem a;
    a.guid = "m";
    a.title = "Election results tonight";
    s.storeItems(feed, {a}, 1000);
    const qint64 id = s.items(ItemFilter::All).first().id;
    QVERIFY(s.setStarred(id, true));
    QCOMPARE(s.favoriteCount(), 1);
    s.addRule("keyword", "election");
    QCOMPARE(s.hiddenCount(), 1);
    QCOMPARE(s.favoriteCount(), 0);
    QCOMPARE(s.items(ItemFilter::Favorites).size(), 0);
    Item it;
    QVERIFY(s.item(id, &it));
    QVERIFY(it.starred);
    for (const Rule &r : s.rules())
      s.removeRule(r.id);
    QCOMPARE(s.favoriteCount(), 1);
    QCOMPARE(s.items(ItemFilter::Favorites).size(), 1);
  }

  void migrateFromSchema1() {
    QTemporaryDir dir;
    const QString path = dir.filePath("zfeed.db");
    {
      const QString conn = "v1";
      QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
      db.setDatabaseName(path);
      QVERIFY(db.open());
      QSqlQuery q(db);
      QVERIFY(q.exec("CREATE TABLE feeds (id INTEGER PRIMARY KEY, url TEXT NOT NULL UNIQUE, title TEXT NOT NULL DEFAULT '',"
                     " site_url TEXT NOT NULL DEFAULT '', folder TEXT NOT NULL DEFAULT '', interval_min INTEGER NOT NULL DEFAULT 60,"
                     " etag TEXT NOT NULL DEFAULT '', last_modified TEXT NOT NULL DEFAULT '', last_fetch INTEGER NOT NULL DEFAULT 0,"
                     " next_fetch INTEGER NOT NULL DEFAULT 0, fail_count INTEGER NOT NULL DEFAULT 0, last_error TEXT NOT NULL DEFAULT '')"));
      QVERIFY(q.exec("CREATE TABLE items (id INTEGER PRIMARY KEY, feed_id INTEGER NOT NULL REFERENCES feeds(id) ON DELETE CASCADE,"
                     " dedupe_key TEXT NOT NULL, title TEXT NOT NULL DEFAULT '', summary TEXT NOT NULL DEFAULT '',"
                     " content TEXT NOT NULL DEFAULT '', author TEXT NOT NULL DEFAULT '', link TEXT NOT NULL DEFAULT '',"
                     " domain TEXT NOT NULL DEFAULT '', published_at INTEGER NOT NULL DEFAULT 0, added_at INTEGER NOT NULL DEFAULT 0,"
                     " is_read INTEGER NOT NULL DEFAULT 0, is_starred INTEGER NOT NULL DEFAULT 0, force_shown INTEGER NOT NULL DEFAULT 0,"
                     " UNIQUE(feed_id, dedupe_key))"));
      QVERIFY(q.exec("CREATE TABLE item_hidden (item_id INTEGER NOT NULL, rule_id INTEGER NOT NULL, PRIMARY KEY (item_id, rule_id))"));
      QVERIFY(q.exec("CREATE TABLE rules (id INTEGER PRIMARY KEY, kind TEXT NOT NULL, pattern TEXT NOT NULL, fields TEXT NOT NULL DEFAULT 'title,summary,author', enabled INTEGER NOT NULL DEFAULT 1, preset INTEGER NOT NULL DEFAULT 0, UNIQUE(kind, pattern))"));
      QVERIFY(q.exec("CREATE TABLE schema_version (version INTEGER NOT NULL)"));
      QVERIFY(q.exec("INSERT INTO schema_version (version) VALUES (1)"));
      QVERIFY(q.exec("INSERT INTO feeds (id, url, title) VALUES (1, 'https://example.com/feed.xml', 'Example Feed')"));
      QVERIFY(q.exec("INSERT INTO items (feed_id, dedupe_key, title, is_starred) VALUES (1, 'a', 'Kept item', 1)"));
      QVERIFY(q.exec("INSERT INTO items (feed_id, dedupe_key, title, is_starred) VALUES (1, 'b', 'Other item', 0)"));
      db.close();
    }
    QSqlDatabase::removeDatabase("v1");
    {
      Store s;
      QString err;
      QVERIFY2(s.open(path, &err), qPrintable(err));
      QCOMPARE(s.schemaVersion(), 2);
      QCOMPARE(latestSchemaVersion(), 2);
      QCOMPARE(s.feeds().size(), 1);
      QCOMPARE(s.items(ItemFilter::All).size(), 2);
      QCOMPARE(s.favoriteCount(), 1);
      const qint64 id = s.items(ItemFilter::Favorites).first().id;
      QVERIFY(s.setStarred(id, false));
      QVERIFY(s.setStarred(id, true));
    }
    QVERIFY(QFile::exists(path + ".pre-schema-1.bak"));
  }

  void sanitizer() {
    int blocked = 0;
    const QString out = html::sanitize(
        "<p onclick=\"x()\">Hi</p><script>alert(1)</script><img src=\"https://example.com/a.png\">"
        "<img src=\"file:///etc/passwd\"><a href=\"javascript:alert(1)\">bad</a>"
        "<a href=\"https://example.com/ok\">ok</a><iframe src=\"https://example.com\"></iframe>",
        &blocked, false);
    QVERIFY(!out.contains("script", Qt::CaseInsensitive));
    QVERIFY(!out.contains("onclick", Qt::CaseInsensitive));
    QVERIFY(!out.contains("example.com/a.png"));
    QVERIFY(!out.contains("passwd"));
    QVERIFY(!out.contains("javascript:", Qt::CaseInsensitive));
    QVERIFY(!out.contains("iframe", Qt::CaseInsensitive));
    QVERIFY(out.contains("https://example.com/ok"));
    QCOMPARE(blocked, 1);
  }
};

QTEST_MAIN(TstCore)
#include "tst_core.moc"
