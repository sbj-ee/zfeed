#include "Fetcher.hpp"
#include "MockServer.hpp"
#include "Store.hpp"

#include <QDateTime>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace zfeed;

class TstFetch : public QObject {
  Q_OBJECT
private:
  std::unique_ptr<QTemporaryDir> dir;
  std::unique_ptr<Store> store;
  std::unique_ptr<MockServer> server;
  std::unique_ptr<Fetcher> fetcher;

  bool run(qint64 id) {
    QSignalSpy done(fetcher.get(), &Fetcher::refreshFinished);
    fetcher->refreshFeed(id);
    return !done.isEmpty() || done.wait(10000);
  }
  Feed get(qint64 id) {
    Feed f;
    store->feed(id, &f);
    return f;
  }

private slots:
  void init() {
    dir = std::make_unique<QTemporaryDir>();
    store = std::make_unique<Store>();
    QVERIFY(store->open(dir->filePath("zfeed.db")));
    server = std::make_unique<MockServer>();
    QVERIFY(server->start());
    fetcher = std::make_unique<Fetcher>(store.get());
    fetcher->setUserAgent("zfeed/" ZFEED_TEST_VERSION " (+https://github.com/sbj-ee/zfeed)");
  }
  void cleanup() {
    fetcher.reset();
    server.reset();
    store.reset();
    dir.reset();
  }

  void conditionalGet() {
    MockServer::Response r;
    r.body = "<rss version=\"2.0\"><channel><title>Synthetic</title><item><title>One</title>"
             "<guid>1</guid><link>https://example.com/1?a=1&amp;b=2</link>"
             "<description>&lt;p&gt;Hello&lt;/p&gt;</description></item>"
             "<item><title>Two</title><link>/two</link></item></channel></rss>";
    r.headers.insert("ETag", "\"v1\"");
    r.headers.insert("Last-Modified", "Wed, 30 Dec 2026 22:45:00 GMT");
    server->routes.insert("/feed", r);
    const qint64 id = store->addFeed(server->url("/feed"));
    QVERIFY(run(id));
    Feed f = get(id);
    QVERIFY2(f.lastError.isEmpty(), qPrintable(f.lastError));
    QCOMPARE(f.title, QStringLiteral("Synthetic"));
    QCOMPARE(f.etag, QStringLiteral("\"v1\""));
    QCOMPARE(f.lastModified, QStringLiteral("Wed, 30 Dec 2026 22:45:00 GMT"));
    QVERIFY(f.nextFetch >= f.lastFetch + 3600);
    QCOMPARE(store->items(ItemFilter::All).size(), 2);
    for (const Item &it : store->items(ItemFilter::All)) {
      if (it.title == "One") {
        QCOMPARE(it.link, QStringLiteral("https://example.com/1?a=1&b=2"));
        QCOMPARE(it.summary, QStringLiteral("<p>Hello</p>"));
        store->setRead(it.id, true);
      } else {
        QCOMPARE(it.link, server->url("/two"));
      }
    }
    QCOMPARE(server->requests.size(), 1);
    QVERIFY(!server->requests[0].headers.contains("if-none-match"));
    QCOMPARE(server->requests[0].headers.value("user-agent"),
             QByteArray("zfeed/" ZFEED_TEST_VERSION " (+https://github.com/sbj-ee/zfeed)"));

    server->conditional = true;
    QVERIFY(run(id));
    QCOMPARE(server->requests.size(), 2);
    QCOMPARE(server->requests[1].headers.value("if-none-match"), QByteArray("\"v1\""));
    QCOMPARE(server->requests[1].headers.value("if-modified-since"), QByteArray("Wed, 30 Dec 2026 22:45:00 GMT"));
    f = get(id);
    QCOMPARE(f.failCount, 0);
    QCOMPARE(f.etag, QStringLiteral("\"v1\""));
    QCOMPARE(store->items(ItemFilter::All).size(), 2);
    QCOMPARE(store->unreadCount(), 1);

    // Timed refresh skips feeds that are not due; manual refresh does not.
    fetcher->refreshAll(false);
    QCOMPARE(server->requests.size(), 2);
  }

  void errorsBackoffAndRecovery() {
    MockServer::Response r;
    r.status = 429;
    r.headers.insert("Retry-After", "10800");
    server->routes.insert("/feed", r);
    const qint64 id = store->addFeed(server->url("/feed"));
    QVERIFY(run(id));
    Feed f = get(id);
    QCOMPARE(f.failCount, 1);
    QCOMPARE(f.lastError, QStringLiteral("HTTP 429"));
    QCOMPARE(f.nextFetch - f.lastFetch, 10800LL);

    r.status = 200;
    r.body = "<html>not a feed</html>";
    r.headers = {{"ETag", "\"bad\""}};
    server->routes.insert("/feed", r);
    QVERIFY(run(id));
    f = get(id);
    QCOMPARE(f.failCount, 2);
    QVERIFY(f.etag.isEmpty());
    QVERIFY(f.nextFetch - f.lastFetch >= 4 * 3600);

    r.body = "<feed xmlns=\"http://www.w3.org/2005/Atom\"><title>Recovered</title>"
             "<entry><id>1</id><title>Atom item</title><link href=\"https://example.com/a\"/></entry></feed>";
    r.headers = {{"ETag", "\"good\""}};
    server->routes.insert("/feed", r);
    QVERIFY(run(id));
    f = get(id);
    QCOMPARE(f.failCount, 0);
    QVERIFY(f.lastError.isEmpty());
    QCOMPARE(f.etag, QStringLiteral("\"good\""));
    QCOMPARE(store->items(ItemFilter::All).size(), 1);
  }

  void rejectsOversizedFeed() {
    MockServer::Response r;
    r.body = QByteArray(Fetcher::kMaxBytes + 1, 'x');
    server->routes.insert("/big", r);
    const qint64 id = store->addFeed(server->url("/big"));
    QVERIFY(run(id));
    const Feed f = get(id);
    QCOMPARE(f.failCount, 1);
    QVERIFY2(f.lastError.contains("5 MB"), qPrintable(f.lastError));
    QVERIFY(store->items(ItemFilter::All).isEmpty());
  }

  void sameHostFeedsAllRefresh() {
    for (int i = 0; i < 5; ++i) {
      MockServer::Response r;
      r.body = "<rss><channel><title>F</title></channel></rss>";
      const QString path = QStringLiteral("/f%1").arg(i);
      server->routes.insert(path.toUtf8(), r);
      store->addFeed(server->url(path));
    }
    QSignalSpy done(fetcher.get(), &Fetcher::refreshFinished);
    fetcher->refreshAll(true);
    QTRY_VERIFY_WITH_TIMEOUT(!done.isEmpty(), 10000);
    QCOMPARE(server->requests.size(), 5);
    QVERIFY(!fetcher->isBusy());
  }
};

QTEST_GUILESS_MAIN(TstFetch)
#include "tst_fetch.moc"
