#include "FeedParser.hpp"
#include "Rules.hpp"
#include "Store.hpp"

#include <QTemporaryDir>
#include <QtTest>

using namespace zfeed;

class TstDomains : public QObject {
  Q_OBJECT
private slots:
  void items_data() {
    QTest::addColumn<QString>("rule");
    QTest::addColumn<QString>("feed");
    QTest::addColumn<QString>("link");
    QTest::addColumn<bool>("hidden");
    QTest::newRow("exact link") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com/a") << true;
    QTest::newRow("www subdomain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://www.nytimes.com/a") << true;
    QTest::newRow("nested subdomain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://a.b.nytimes.com/a") << true;
    QTest::newRow("port and query") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com:8443/a?b=c#d") << true;
    QTest::newRow("trailing dot") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://www.nytimes.com./a") << true;
    QTest::newRow("wildcard rule") << QString::fromUtf8("*.nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://www.nytimes.com/a") << true;
    QTest::newRow("url rule") << QString::fromUtf8("https://NYTIMES.com/section") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com/a") << true;
    QTest::newRow("suffix lookalike") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com.example.org/a") << false;
    QTest::newRow("prefix lookalike") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://notnytimes.com/a") << false;
    QTest::newRow("hyphen lookalike") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes-news.com/a") << false;
    QTest::newRow("hyphen prefix") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://fake-nytimes.com/a") << false;
    QTest::newRow("different tld") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.org/a") << false;
    QTest::newRow("parent domain") << QString::fromUtf8("news.nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com/a") << false;
    QTest::newRow("path contains domain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://example.org/nytimes.com/a") << false;
    QTest::newRow("query contains domain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://example.org/?url=https://nytimes.com/a") << false;
    QTest::newRow("fragment contains domain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://example.org/#nytimes.com") << false;
    QTest::newRow("userinfo contains domain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com@example.org/a") << false;
    QTest::newRow("actual host after userinfo") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://example.org@nytimes.com/a") << true;
    QTest::newRow("upper case link") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("HTTPS://WWW.NYTIMES.COM/Article") << true;
    QTest::newRow("mixed case rule") << QString::fromUtf8("  NyTiMeS.CoM  ") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nytimes.com/a") << true;
    QTest::newRow("upper case feed") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://RSS.NYTIMES.COM/rss.xml") << QString::fromUtf8("https://example.org/a") << true;
    QTest::newRow("unicode rule and link") << QString::fromUtf8("bücher.example") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://bücher.example/a") << true;
    QTest::newRow("unicode rule punycode link") << QString::fromUtf8("bücher.example") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://xn--bcher-kva.example/a") << true;
    QTest::newRow("punycode rule unicode link") << QString::fromUtf8("xn--bcher-kva.example") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://www.bücher.example/a") << true;
    QTest::newRow("uppercase idn") << QString::fromUtf8("BÜCHER.EXAMPLE") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://BÜCHER.EXAMPLE/a") << true;
    QTest::newRow("idn feed") << QString::fromUtf8("bücher.example") << QString::fromUtf8("https://feeds.bücher.example/rss") << QString::fromUtf8("https://example.org/a") << true;
    QTest::newRow("idn url rule") << QString::fromUtf8("https://bücher.example/path") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://xn--bcher-kva.example/a") << true;
    QTest::newRow("idn lookalike") << QString::fromUtf8("bücher.example") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://bücher.example.example.org/a") << false;
    QTest::newRow("different idn") << QString::fromUtf8("bücher.example") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://bucher.example/a") << false;
    QTest::newRow("homoglyph") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://nуtimes.com/a") << false;
    QTest::newRow("blocked feed host") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://www.nytimes.com/rss") << QString::fromUtf8("https://example.org/a") << true;
    QTest::newRow("blocked feed subdomain") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://rss.nytimes.com/rss") << QString::fromUtf8("") << true;
    QTest::newRow("neither blocked") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://aggregator.example.com/feed") << QString::fromUtf8("https://example.org/a") << false;
    QTest::newRow("both blocked") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://rss.nytimes.com/rss") << QString::fromUtf8("https://www.nytimes.com/a") << true;
    QTest::newRow("feed lookalike") << QString::fromUtf8("nytimes.com") << QString::fromUtf8("https://nytimes.com.example.org/rss") << QString::fromUtf8("https://example.org/a") << false;
  }

  void items() {
    QFETCH(QString, rule);
    QFETCH(QString, feed);
    QFETCH(QString, link);
    QFETCH(bool, hidden);
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 f = s.addFeed(feed);
    QVERIFY(f > 0);
    ParsedItem p;
    p.guid = "1";
    p.title = "Synthetic article";
    p.link = link;
    QCOMPARE(s.storeItems(f, {p}, 1000), 1);
    const auto before = s.items(ItemFilter::All);
    QCOMPARE(before.size(), 1);
    const qint64 id = before.first().id;

    // A new rule applies to existing items.
    const qint64 r = s.addRule("domain", rule);
    QVERIFY(r > 0);
    Item it;
    QVERIFY(s.item(id, &it));
    QCOMPARE(it.hidden, hidden);
    QCOMPARE(s.hiddenCount(), hidden ? 1 : 0);

    // Newly fetched items are filtered the same way.
    p.guid = "2";
    int hiddenNew = 0;
    QCOMPARE(s.storeItems(f, {p}, 1001, &hiddenNew), 1);
    QCOMPARE(hiddenNew, hidden ? 1 : 0);

    QVERIFY(s.removeRule(r));
    QCOMPARE(s.hiddenCount(), 0);
    QCOMPARE(s.items(ItemFilter::All).size(), 2);
  }

  void normalization() {
    QCOMPARE(normalizeDomain(QString::fromUtf8("BÜCHER.example.")), QStringLiteral("xn--bcher-kva.example"));
    QCOMPARE(hostOf(QString::fromUtf8("https://Sub.BÜCHER.example./a")), QStringLiteral("sub.xn--bcher-kva.example"));
    QCOMPARE(hostOf("https://sub.xn--bcher-kva.example/a"), QStringLiteral("sub.xn--bcher-kva.example"));
    QVERIFY(!domainMatches("", QString()));
    QVERIFY(!domainMatches("example.com", ""));
    QVERIFY(!domainMatches("", "example.com"));
    for (const char *bad : {"", "   ", "com", "*.", "bad domain.com", "-bad.example.com", "example..com"})
      QVERIFY2(normalizeDomain(QString::fromLatin1(bad)).isEmpty(), bad);
  }

  void hackerNews() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 f = s.addFeed("https://hnrss.org/frontpage?points=150");
    QVERIFY(f > 0);
    const QByteArray xml =
        "<rss version=\"2.0\"><channel><title>Synthetic Hacker News</title><link>https://news.ycombinator.com/</link>"
        "<item><guid>1</guid><title>News article</title><link>https://www.nytimes.com/example</link></item>"
        "<item><guid>2</guid><title>Subdomain article</title><link>https://feeds.bbci.example/x</link></item>"
        "<item><guid>3</guid><title>Discussion</title><link>https://news.ycombinator.com/item?id=3</link></item>"
        "<item><guid>4</guid><title>Engineering article</title><link>https://example.org/engineering</link>"
        "<description>Mentions nytimes.com</description></item>"
        "<item><guid>5</guid><title>Lookalike</title><link>https://nytimes.com.example.org/x</link></item>"
        "<item><guid>6</guid><title>Subscriber article</title><link>https://www.bbc.co.uk/news/x</link></item>"
        "</channel></rss>";
    ParsedFeed parsed;
    QString err;
    QVERIFY2(parseFeed(xml, &parsed, &err), qPrintable(err));
    QCOMPARE(parsed.items.size(), 6);
    QCOMPARE(s.storeItems(f, parsed.items, 1000), 6);
    QCOMPARE(s.hiddenCount(), 0); // The preset is off by default.

    for (const QString &d : newsPresetDomains())
      QVERIFY(s.addRule("domain", d, true) > 0);
    QStringList hidden;
    for (const Item &it : s.items(ItemFilter::Hidden))
      hidden << it.title;
    hidden.sort();
    QCOMPARE(hidden, QStringList({"News article", "Subscriber article"}));
    QCOMPARE(s.items(ItemFilter::All).size(), 4);

    // Blocking Hacker News itself hides its discussion links.
    const qint64 hn = s.addRule("domain", "news.ycombinator.com");
    QVERIFY(hn > 0);
    QCOMPARE(s.hiddenCount(), 3);

    // A rule on the Hacker News feed host hides every item from that feed.
    const qint64 feedRule = s.addRule("domain", "hnrss.org");
    QVERIFY(feedRule > 0);
    QCOMPARE(s.hiddenCount(), 6);
    QVERIFY(s.setRuleEnabled(feedRule, false));
    QCOMPARE(s.hiddenCount(), 3);
  }

};

QTEST_GUILESS_MAIN(TstDomains)
#include "tst_domains.moc"
