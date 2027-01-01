#include "MainWindow.hpp"
#include "ReadStateDelegate.hpp"
#include "MockServer.hpp"
#include "SafeHtmlView.hpp"
#include "Synthetic.hpp"

#include <QAction>
#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QIcon>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QPushButton>
#include <QDir>
#include <QLabel>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>

using namespace zfeed;

class UrlHandler : public QObject {
  Q_OBJECT
public:
  QList<QUrl> opened;
public slots:
  void open(const QUrl &u) { opened << u; }
};

class TstUi : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() { qputenv("ZFEED_NO_STARTUP_NETWORK", "1"); }

  void panesAndReadState() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    populateSynthetic(s);
    MainWindow w(&s);
    w.show();
    auto *tree = w.findChild<QTreeWidget *>("feedTree");
    auto *list = w.findChild<QListWidget *>("itemList");
    auto *reader = w.findChild<SafeHtmlView *>("reader");
    QVERIFY(tree && list && reader);
    QVERIFY(w.windowTitle().contains(QStringLiteral(ZFEED_TEST_VERSION)));
    QCOMPARE(list->count(), 7);
    QVERIFY(w.hiddenCounterText().contains("2 hidden by rules"));

    QListWidgetItem *row = nullptr;
    for (int i = 0; i < list->count(); ++i)
      if (list->item(i)->text().startsWith("Debugging a BGP"))
        row = list->item(i);
    QVERIFY(row);
    QVERIFY(row->font().bold());
    const int before = s.unreadCount();
    list->setCurrentItem(row);
    row->setSelected(true);
    QTRY_VERIFY(reader->toPlainText().contains("unexpected route"));
    QCOMPARE(s.unreadCount(), before - 1);

    UrlHandler handler;
    QDesktopServices::setUrlHandler("https", &handler, "open");
    w.openCurrentInBrowser();
    QCOMPARE(handler.opened.size(), 1);
    QCOMPARE(handler.opened.first(), QUrl("https://example.com/posts/1"));
    QDesktopServices::unsetUrlHandler("https");

    w.markAllRead();
    QCOMPARE(s.unreadCount(), 0);
  }


  void favoriteTogglesAndListing() {
    QTemporaryDir dir;
    const QString path = dir.filePath("zfeed.db");
    Store s;
    QVERIFY(s.open(path));
    populateSynthetic(s);
    MainWindow w(&s);
    w.resize(1100, 700);
    w.show();
    auto *tree = w.findChild<QTreeWidget *>("feedTree");
    auto *list = w.findChild<QListWidget *>("itemList");
    auto *reader = w.findChild<SafeHtmlView *>("reader");
    auto *fav = w.findChild<QAction *>("favorite");
    QVERIFY(tree && list && reader && fav);
    QVERIFY(fav->isCheckable());
    QCOMPARE(fav->shortcut(), QKeySequence(Qt::Key_S));
    QCOMPARE(fav->shortcut().toString(QKeySequence::NativeText), QStringLiteral("S"));
    QCOMPARE(tree->topLevelItem(0)->text(0).startsWith("All Items"), true);
    QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("Favorites (0)"));

    auto findRow = [&](const QString &prefix) -> QListWidgetItem * {
      for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->text().startsWith(prefix))
          return list->item(i);
      return nullptr;
    };
    auto starred = [&](const QString &title) {
      for (const Item &it : s.items(ItemFilter::All))
        if (it.title == title)
          return it.starred;
      for (const Item &it : s.items(ItemFilter::Hidden))
        if (it.title == title)
          return it.starred;
      return false;
    };

    QListWidgetItem *bgp = findRow("Debugging a BGP");
    QVERIFY(bgp);
    list->setCurrentItem(bgp);
    QTRY_VERIFY(reader->toPlainText().contains(QStringLiteral("\u2606")));
    w.activateWindow();
    list->setFocus();
    QVERIFY(QTest::qWaitForWindowActive(&w));
    QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : list, Qt::Key_S);
    QTRY_VERIFY(starred("Debugging a BGP route leak"));
    QVERIFY(fav->isChecked());
    QTRY_VERIFY(reader->toPlainText().contains(QStringLiteral("\u2605")));
    QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("Favorites (1)"));

    QListWidgetItem *fs = findRow("New filesystem");
    QVERIFY(fs);
    list->setCurrentItem(fs);
    QTRY_COMPARE(w.findChild<QAction *>("favorite")->isChecked(), false);
    fav->trigger();
    QTRY_VERIFY(starred("New filesystem changes in this release"));
    QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("Favorites (2)"));

    QListWidgetItem *bench = findRow("Building a low-noise");
    QVERIFY(bench);
    list->setCurrentItem(bench);
    QApplication::processEvents();
    const QRect vr = list->visualItemRect(bench);
    auto *delegate = dynamic_cast<ItemListDelegate *>(list->itemDelegate());
    QVERIFY(delegate);
    const QPoint star = ItemListDelegate::starRect(vr).center();
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, star);
    QTRY_VERIFY(starred("Building a low-noise bench supply"));
    QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("Favorites (3)"));

    // Header star toggles the open item and stays in sync with the list.
    QTRY_VERIFY(reader->toPlainText().contains(QStringLiteral("\u2605")));
    QVERIFY(QMetaObject::invokeMethod(reader, "linkActivated", Q_ARG(QUrl, QUrl("zfeed:favorite"))));
    QTRY_VERIFY(!starred("Building a low-noise bench supply"));
    QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("Favorites (2)"));
    QVERIFY(QMetaObject::invokeMethod(reader, "linkActivated", Q_ARG(QUrl, QUrl("zfeed:favorite"))));
    QTRY_VERIFY(starred("Building a low-noise bench supply"));

    tree->setCurrentItem(tree->topLevelItem(1));
    QTRY_COMPARE(list->count(), 3);
    QStringList titles;
    for (int i = 0; i < list->count(); ++i)
      titles << list->item(i)->text();
    QVERIFY(titles.join('\n').contains("Debugging a BGP"));
    QVERIFY(titles.join('\n').contains("New filesystem"));
    QVERIFY(titles.join('\n').contains("Building a low-noise"));

    w.markAllRead();
    QCOMPARE(s.favoriteCount(), 3);
    tree->setCurrentItem(tree->topLevelItem(1));
    QTRY_COMPARE(list->count(), 3);
  }

  void hiddenPeek() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    populateSynthetic(s);
    MainWindow w(&s);
    w.show();
    int seen = 0;
    QString text;
    QTimer::singleShot(50, &w, [&] {
      auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      if (!d)
        return;
      auto *list = d->findChild<QListWidget *>("hiddenList");
      if (list) {
        seen = list->count();
        for (int i = 0; i < list->count(); ++i)
          text += list->item(i)->text();
        list->setCurrentRow(0);
        d->findChild<QPushButton *>("showHiddenItem")->click();
      }
      d->accept();
    });
    w.showHiddenDialog();
    QCOMPARE(seen, 2);
    QVERIFY(text.contains("giveaway"));
    QVERIFY(text.contains("political season"));
    QCOMPARE(w.hiddenCount(), 1);
  }

  void rulesDialogAddsMute() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    populateSynthetic(s);
    MainWindow w(&s);
    QTimer::singleShot(50, &w, [&] {
      auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      if (!d)
        return;
      d->findChild<QLineEdit *>("rulePattern")->setText("latency");
      d->findChild<QPushButton *>("addMute")->click();
      d->accept();
    });
    w.showRulesDialog();
    QCOMPARE(w.hiddenCount(), 3);
  }

  void firstRunPreset_data() {
    QTest::addColumn<bool>("accept");
    QTest::newRow("decline") << false;
    QTest::newRow("accept") << true;
  }
  void firstRunPreset() {
    QFETCH(bool, accept);
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    populateSynthetic(s);
    MainWindow w(&s);
    for (const Rule &r : s.rules())
      QVERIFY(r.kind != "domain");
    QString prompt;
    QTimer::singleShot(50, &w, [&] {
      auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      if (!box)
        return;
      prompt = box->text() + box->informativeText();
      for (QAbstractButton *b : box->buttons()) {
        if (b->text() == (accept ? "Add Preset" : "Not Now"))
          b->click();
      }
    });
    w.showFirstRunPromptIfNeeded();
    QVERIFY(!prompt.isEmpty());
    QVERIFY(!prompt.contains("v0.2"));
    QCOMPARE(s.setting("news_preset"), accept ? QStringLiteral("on") : QStringLiteral("off"));
    QCOMPARE(w.hiddenCount(), accept ? 3 : 2);
    // Shown only once.
    w.showFirstRunPromptIfNeeded();
  }

  void addAndImport() {
    QTemporaryDir dir;
    MockServer server;
    QVERIFY(server.start());
    MockServer::Response r;
    r.body = "<rss><channel><title>Mock</title><item><title>Fetched</title><guid>1</guid></item></channel></rss>";
    server.routes.insert("/a", r);
    server.routes.insert("/b", r);
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    MainWindow w(&s);
    QString err;
    QVERIFY(w.addFeedUrl(server.url("/a"), &err));
    QVERIFY(!w.addFeedUrl(server.url("/a"), &err));
    QVERIFY(!w.addFeedUrl("file:///tmp/feed.xml", &err));
    QTRY_COMPARE_WITH_TIMEOUT(s.items(ItemFilter::All).size(), 1, 5000);

    QFile f(dir.filePath("subs.opml"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QStringLiteral("<opml version=\"2.0\"><body><outline text=\"Group\">"
                           "<outline text=\"A\" xmlUrl=\"%1\"/><outline text=\"B\" xmlUrl=\"%2\"/>"
                           "<outline text=\"C\" xmlUrl=\"ftp://example.com/c\"/></outline></body></opml>")
                .arg(server.url("/a"), server.url("/b"))
                .toUtf8());
    f.close();
    QTRY_VERIFY(!w.fetcher()->isBusy());
    QCOMPARE(w.importOpmlFile(f.fileName(), &err), 1);
    QTRY_COMPARE_WITH_TIMEOUT(s.items(ItemFilter::All).size(), 2, 5000);
    Feed b;
    QVERIFY(s.feed(s.feedIdForUrl(server.url("/b")), &b));
    QCOMPARE(b.folder, QStringLiteral("Group"));
  }


  void menuBarIsInWindowWithFileMenu() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    MainWindow w(&s);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QMenuBar *bar = w.menuBar();
    QVERIFY(bar);
    QVERIFY(!bar->isNativeMenuBar());
    QVERIFY(bar->isVisible());
    QVERIFY(bar->height() > 0);
    QStringList titles;
    for (QAction *a : bar->actions())
      titles << a->text();
    QVERIFY2(titles.contains(QStringLiteral("&File")), qPrintable(titles.join(", ")));
  }

  void importOpmlHasCtrlOShortcut() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    MainWindow w(&s);
    w.show();
    auto *imp = w.findChild<QAction *>("importOpml");
    QVERIFY(imp);
    QCOMPARE(imp->shortcut(), QKeySequence(QKeySequence::Open));
    QCOMPARE(imp->shortcut(), QKeySequence(QStringLiteral("Ctrl+O")));
    QVERIFY(imp->isEnabled());
  }

  void emptyStateHint() {
    QTemporaryDir dir;
    MockServer server;
    QVERIFY(server.start());
    MockServer::Response r;
    r.body = "<rss><channel><title>Mock</title><item><title>Fetched</title><guid>1</guid></item></channel></rss>";
    server.routes.insert("/a", r);
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    MainWindow w(&s);
    w.show();
    auto *hint = w.findChild<QLabel *>("emptyHint");
    QVERIFY(hint);
    QTRY_VERIFY(hint->isVisible());
    QCOMPARE(hint->text(), QStringLiteral("No feeds yet, use File > Import OPML or Add Feed"));

    QFile f(dir.filePath("subs.opml"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QStringLiteral("<opml version=\"2.0\"><body><outline text=\"A\" xmlUrl=\"%1\"/></body></opml>")
                .arg(server.url("/a"))
                .toUtf8());
    f.close();
    QString err;
    QCOMPARE(w.importOpmlFile(f.fileName(), &err), 1);
    QVERIFY(!hint->isVisible());
    QTRY_VERIFY(!w.fetcher()->isBusy());
    QVERIFY(!hint->isVisible());
  }

  void commandLineImportOpml() {
#ifndef ZFEED_BINARY
    QSKIP("ZFEED_BINARY not defined");
#else
    QTemporaryDir dir;
    MockServer server;
    QVERIFY(server.start());
    MockServer::Response r;
    r.body = "<rss><channel><title>Mock</title><item><title>Fetched</title><guid>1</guid></item></channel></rss>";
    server.routes.insert("/a", r);
    server.routes.insert("/b", r);
    const QString opml = dir.filePath("subs.opml");
    {
      QFile f(opml);
      QVERIFY(f.open(QIODevice::WriteOnly));
      f.write(QStringLiteral("<opml version=\"2.0\"><body><outline text=\"Group\">"
                             "<outline text=\"A\" xmlUrl=\"%1\"/><outline text=\"B\" xmlUrl=\"%2\"/>"
                             "</outline></body></opml>")
                  .arg(server.url("/a"), server.url("/b"))
                  .toUtf8());
    }
    const QString db = dir.filePath("cli.db");
    const QString home = dir.filePath("home");
    QVERIFY(QDir().mkpath(home));

    auto run = [&](const QStringList &args, QByteArray *stderrOut) {
      QProcess p;
      QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
      env.insert("HOME", home);
      env.insert("XDG_DATA_HOME", home + "/.local/share");
      env.insert("XDG_CONFIG_HOME", home + "/.config");
      env.insert("QT_QPA_PLATFORM", "offscreen");
      env.insert("ZFEED_NO_STARTUP_NETWORK", "1");
      p.setProcessEnvironment(env);
      p.start(QStringLiteral(ZFEED_BINARY), args);
      if (!p.waitForStarted(5000))
        return false;
      // The import happens before the window opens; give it time, then quit.
      QTest::qWait(2500);
      p.terminate();
      if (!p.waitForFinished(5000)) {
        p.kill();
        p.waitForFinished(2000);
      }
      *stderrOut = p.readAllStandardError();
      return true;
    };
    auto feedCount = [](const QString &path) {
      if (!QFile::exists(path))
        return -1;
      int n = -1;
      {
        QSqlDatabase d = QSqlDatabase::addDatabase("QSQLITE", "cli-check");
        d.setDatabaseName(path);
        if (d.open()) {
          QSqlQuery q(d);
          if (q.exec("SELECT COUNT(*) FROM feeds") && q.next())
            n = q.value(0).toInt();
          d.close();
        }
      }
      QSqlDatabase::removeDatabase("cli-check");
      return n;
    };

    QByteArray errOut;
    QVERIFY(run({"--database", db, "--import-opml", opml}, &errOut));
    QVERIFY2(errOut.contains("added 2 feed(s)"), errOut.constData());
    QCOMPARE(feedCount(db), 2);
    // --database was respected: nothing went into the default database.
    QVERIFY(!QFile::exists(home + "/.local/share/zfeed/zfeed.db"));

    // Importing again adds nothing new.
    QVERIFY(run({"--database", db, "--import-opml", opml}, &errOut));
    QVERIFY2(errOut.contains("added 0 feed(s)"), errOut.constData());
    QCOMPARE(feedCount(db), 2);

    // A missing file reports the error and still opens.
    const QString db2 = dir.filePath("cli2.db");
    QVERIFY(run({"--database", db2, "--import-opml", dir.filePath("missing.opml")}, &errOut));
    QVERIFY2(errOut.contains("OPML import failed"), errOut.constData());
    QCOMPARE(feedCount(db2), 0);
#endif
  }

  void readerBlocksResources() {
    SafeHtmlView view;
    MockServer server;
    QVERIFY(server.start());
    view.showHtml(QStringLiteral("<p>Visible</p><script>hiddenScript()</script><img src=\"%1\">")
                      .arg(server.url("/tracker.png")),
                  QUrl("https://example.com/"));
    QVERIFY(view.toPlainText().contains("Visible"));
    QVERIFY(!view.toPlainText().contains("hiddenScript"));
    QVERIFY(view.blockedImages() >= 1);
    view.document()->resource(QTextDocument::ImageResource, QUrl(server.url("/tracker2.png")));
    QTest::qWait(50);
    QVERIFY(server.requests.isEmpty());
  }
};

QTEST_MAIN(TstUi)
#include "tst_ui.moc"
