#include "ArticleHtml.hpp"
#include "HtmlSanitizer.hpp"
#include "MainWindow.hpp"
#include "MockServer.hpp"
#include "ReadStateDelegate.hpp"
#include "SafeHtmlView.hpp"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QFontMetrics>
#include <functional>
#include <QImage>
#include <QListWidget>
#include <QPainter>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTreeWidget>
#include <QtTest>

using namespace zfeed;

namespace {
QString fixture(const QString &name) {
  QFile f(QStringLiteral(ZFEED_SOURCE_DIR "/tests/fixtures/") + name);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  return QString::fromUtf8(f.readAll());
}

int anchorCount(const QString &html) { return html.count(QStringLiteral("<a ")); }

QPalette darkPalette() {
  QPalette p;
  p.setColor(QPalette::Base, QColor(0x1e, 0x1e, 0x1e));
  p.setColor(QPalette::Text, QColor(0xe6, 0xe6, 0xe6));
  p.setColor(QPalette::Highlight, QColor(0x2a, 0x9d, 0x9a));
  p.setColor(QPalette::HighlightedText, Qt::white);
  return p;
}
} // namespace

class TstArticle : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() { qputenv("ZFEED_NO_STARTUP_NETWORK", "1"); }

  void plainTextDetection() {
    const QString nanog = fixture("nanog-routing-report.txt");
    QVERIFY(!nanog.isEmpty());
    QVERIFY(!article::looksLikeHtml(nanog));
    QVERIFY(article::looksTabular(nanog));
    // Angle-bracketed addresses in plain mail are not HTML tags.
    QVERIFY(!article::looksLikeHtml(QStringLiteral("Contact <maintainer@example.com> or <bob@example.org>\nnext line")));
    QVERIFY(article::looksLikeHtml(fixture("hackaday-this-week-in-security.html")));
    QVERIFY(article::looksLikeHtml(QStringLiteral("Hello<br>world")));
    QVERIFY(!article::looksTabular(QStringLiteral("Just a normal paragraph of text.\nIt wraps over two lines.\n")));
  }

  void plainTextKeepsNewlines() {
    SafeHtmlView view;
    const QString nanog = fixture("nanog-routing-report.txt");
    view.showArticle(QString(), nanog, QUrl());
    const QString shown = view.toPlainText();
    QVERIFY(shown.contains(QStringLiteral("state of the Global\nIPv4 Routing Table")));
    QVERIFY(shown.contains(QStringLiteral("<maintainer\uFF20example.com>")) || shown.contains(QStringLiteral("<maintainer")));
    // Every source line is still its own line.
    const int sourceLines = nanog.trimmed().count(QLatin1Char('\n')) + 1;
    QCOMPARE(shown.trimmed().count(QLatin1Char('\n')) + 1, sourceLines);

    // Non-tabular plain text keeps newlines and runs of spaces too.
    SafeHtmlView prose;
    prose.showArticle(QString(), QStringLiteral("Line one\nLine two  with spaces\n\nLine four"), QUrl());
    QVERIFY(prose.toPlainText().contains(QStringLiteral("Line one\nLine two")));
    QVERIFY(prose.toPlainText().contains(QStringLiteral("Line four")));
    QVERIFY(!article::renderBody(QStringLiteral("a\nb")).contains(QStringLiteral("<pre")));
  }

  void tabularTextUsesMonospace() {
    QTextDocument doc;
    doc.setHtml(article::renderBody(fixture("nanog-routing-report.txt")));
    bool found = false;
    for (QTextBlock b = doc.begin(); b != doc.end(); b = b.next()) {
      if (!b.text().contains(QStringLiteral("1091213")))
        continue;
      found = true;
      QCOMPARE(b.blockFormat().nonBreakableLines(), true);
      for (auto it = b.begin(); !it.atEnd(); ++it)
        QCOMPARE(it.fragment().charFormat().font().family(), QStringLiteral("monospace"));
    }
    QVERIFY(found);

    QTextDocument prose;
    prose.setHtml(article::renderBody(QStringLiteral("Line one\nLine two")));
    for (auto it = prose.begin().begin(); !it.atEnd(); ++it)
      QVERIFY(it.fragment().charFormat().font().family() != QStringLiteral("monospace"));
  }

  void linkification() {
    // Bare URL, trailing punctuation left outside the link.
    QString out = article::renderBody(QStringLiteral("See https://example.com/a."));
    QVERIFY2(out.contains(QStringLiteral("<a href=\"https://example.com/a\">https://example.com/a</a>.")), qPrintable(out));
    out = article::renderBody(QStringLiteral("(see https://example.com/b), then https://example.com/c(d)!"));
    QVERIFY2(out.contains(QStringLiteral("href=\"https://example.com/b\">https://example.com/b</a>),")), qPrintable(out));
    QVERIFY2(out.contains(QStringLiteral("href=\"https://example.com/c(d)\">https://example.com/c(d)</a>!")), qPrintable(out));
    // www.
    out = article::renderBody(QStringLiteral("Go to www.example.com today"));
    QVERIFY2(out.contains(QStringLiteral("href=\"http://www.example.com\"")), qPrintable(out));
    // mailto
    out = article::renderBody(QStringLiteral("Mail alice@example.com, please"));
    QVERIFY2(out.contains(QStringLiteral("<a href=\"mailto:alice@example.com\">alice@example.com</a>,")), qPrintable(out));
    // Query strings with &
    out = article::renderBody(QStringLiteral("https://example.com/?a=1&b=2"));
    QVERIFY2(out.contains(QStringLiteral("href=\"https://example.com/?a=1&amp;b=2\"")), qPrintable(out));

    // HTML: don't double-link URLs already inside <a>, link bare ones in text.
    out = article::renderBody(QStringLiteral("<p>See <a href=\"https://example.com/x\">https://example.com/x</a> and "
                                             "https://example.com/y or bob@example.org.</p>"));
    QCOMPARE(anchorCount(out), 3);
    QVERIFY2(!out.contains(QStringLiteral("<a href=\"https://example.com/x\"><a")), qPrintable(out));
    QVERIFY2(out.contains(QStringLiteral("href=\"https://example.com/y\"")), qPrintable(out));
    QVERIFY2(out.contains(QStringLiteral("href=\"mailto:bob@example.org\"")), qPrintable(out));
    // URLs in attributes are untouched.
    out = article::renderBody(QStringLiteral("<p><img src=\"data:image/png;base64,AAAA\" alt=\"https://example.com\"></p>"));
    QCOMPARE(anchorCount(out), 0);
    // Other schemes are not linkified.
    out = article::renderBody(QStringLiteral("javascript:alert(1) file:///etc/passwd ftp://example.com/x"));
    QCOMPARE(anchorCount(out), 0);
  }

  void htmlElementsRender() {
    SafeHtmlView view;
    view.resize(900, 700);
    view.show();
    const QString png = QStringLiteral(
        "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==");
    const QString html = QStringLiteral("<h1>Heading one</h1><h2>Heading two</h2><p>Para with <b>bold</b> and <i>italic</i>.</p>"
                                        "<ul><li>Bullet</li></ul><ol><li>Numbered</li></ol>"
                                        "<blockquote><p>Quoted text</p></blockquote>"
                                        "<pre>code line 1\n  code line 2</pre><p>Inline <code>x = 1</code></p>"
                                        "<p><img src=\"%1\" alt=\"dot\"></p>")
                             .arg(png);
    view.showArticle(QString(), html, QUrl());
    const QString text = view.toPlainText();
    for (const char *s : {"Heading one", "Heading two", "Para with bold", "Bullet", "Numbered", "Quoted text",
                          "code line 1", "  code line 2", "x = 1"})
      QVERIFY2(text.contains(QString::fromUtf8(s)), s);
    const QString rendered = view.renderedHtml();
    for (const char *s : {"<h1>", "<ul>", "<ol>", "<blockquote>", "<pre>", "<code>", "<img"})
      QVERIFY2(rendered.contains(QString::fromLatin1(s)), s);
    // The inline image is available to the document.
    const QVariant img = view.document()->resource(QTextDocument::ImageResource, QUrl(png));
    QVERIFY(img.isValid());

    // Real HTML fixture keeps its structure.
    SafeHtmlView hack;
    hack.showArticle(QString(), fixture("hackaday-this-week-in-security.html"), QUrl());
    QVERIFY(hack.renderedHtml().contains(QStringLiteral("<h2>Ansible Galaxy breached</h2>")));
    QVERIFY(hack.toPlainText().contains(QStringLiteral("found a backdoor")));

    // Readable width: wide views get side margins.
    view.resize(1600, 700);
    QTest::qWait(20);
    QVERIFY(view.viewport()->x() > 100);
    view.resize(700, 700);
    QTest::qWait(20);
    QVERIFY(view.viewport()->x() < 40);
  }

  void openOriginalLink() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed.xml", "Example", "");
    ParsedItem p;
    p.guid = "1";
    p.title = "An article";
    p.content = "<p>Body</p>";
    p.link = "https://example.com/posts/1";
    s.storeItems(feed, {p}, QDateTime::currentSecsSinceEpoch());
    MainWindow w(&s);
    w.show();
    w.selectItem(s.items(ItemFilter::All).first().id);
    auto *reader = w.findChild<SafeHtmlView *>("reader");
    QVERIFY(reader);
    const QString html = reader->renderedHtml();
    QVERIFY2(html.contains(QStringLiteral("href=\"https://example.com/posts/1\">Open original</a>")), qPrintable(html));
    QVERIFY(reader->toPlainText().contains(QStringLiteral("Open original")));
    QVERIFY(html.indexOf(QStringLiteral("An article")) < html.indexOf(QStringLiteral("Open original")));

    // No link for items without an http(s) URL.
    const QString header = article::renderHeader("T", "F", "", "", "javascript:alert(1)", QPalette());
    QVERIFY(!header.contains(QStringLiteral("Open original")));
  }

  void sanitizationStillApplies() {
    // Scripts, event handlers, javascript: links and remote images in HTML bodies.
    SafeHtmlView view;
    MockServer server;
    QVERIFY(server.start());
    const QString html = QStringLiteral("<p onclick=\"x()\">Visible</p><script>hiddenScript()</script>"
                                        "<img src=\"%1\"><img src=\"file:///etc/passwd\">"
                                        "<a href=\"javascript:alert(1)\">bad</a><iframe src=\"%1\"></iframe>"
                                        "<p>Bare https://example.com/ok</p>")
                             .arg(server.url("/tracker.png"));
    view.showArticle(QString(), html, QUrl("https://example.com/"));
    const QString rendered = view.renderedHtml();
    QVERIFY(view.toPlainText().contains("Visible"));
    QVERIFY(!view.toPlainText().contains("hiddenScript"));
    QVERIFY(!rendered.contains("script", Qt::CaseInsensitive));
    QVERIFY(!rendered.contains("onclick", Qt::CaseInsensitive));
    QVERIFY(!rendered.contains("tracker.png"));
    QVERIFY(!rendered.contains("passwd"));
    QVERIFY(!rendered.contains("javascript:", Qt::CaseInsensitive));
    QVERIFY(!rendered.contains("iframe", Qt::CaseInsensitive));
    QVERIFY(view.blockedImages() >= 1);
    QVERIFY(rendered.contains("href=\"https://example.com/ok\""));
    view.document()->resource(QTextDocument::ImageResource, QUrl(server.url("/tracker2.png")));
    QTest::qWait(50);
    QVERIFY(server.requests.isEmpty());

    // The same input through renderBody matches the sanitizer, plus linkification only.
    int blocked = 0;
    const QString sanitized = html::sanitize(html, &blocked, false);
    QCOMPARE(view.blockedImages() >= blocked, true);
    QVERIFY(sanitized.contains("Visible"));

    // Plain text is escaped, never interpreted as markup.
    SafeHtmlView plain;
    plain.showArticle(QString(), QStringLiteral("a < b & c > d\n<img src=x onerror=alert(1)>\n<script>evil()</script>"), QUrl());
    // "<img" is a known tag, so this body is treated as HTML and sanitized.
    QVERIFY(!plain.renderedHtml().contains("onerror"));
    SafeHtmlView plain2;
    plain2.showArticle(QString(), QStringLiteral("if a < b && c > d then\n<notatag> stays"), QUrl());
    QVERIFY(plain2.toPlainText().contains(QStringLiteral("if a < b && c > d then")));
    QVERIFY(plain2.toPlainText().contains(QStringLiteral("<notatag> stays")));
  }


  void favoriteStarColors() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed.xml", "Example");
    ParsedItem a;
    a.guid = "1";
    a.title = "Starred row";
    a.content = "<p>Body</p>";
    s.storeItems(feed, {a}, QDateTime::currentSecsSinceEpoch());
    MainWindow w(&s);
    w.show();
    auto *list = w.findChild<QListWidget *>("itemList");
    QVERIFY(list && list->count() == 1);
    auto *delegate = dynamic_cast<ItemListDelegate *>(list->itemDelegate());
    QVERIFY(delegate);
    QListWidgetItem *row = list->item(0);
    QVERIFY(row->data(StarredRole).isValid());

    auto render = [&](bool starred, bool selected) {
      row->setData(StarredRole, starred);
      QStyleOptionViewItem opt;
      opt.initFrom(list);
      opt.palette = darkPalette();
      opt.rect = QRect(0, 0, 300, 44);
      opt.state = QStyle::State_Enabled | (selected ? QStyle::State_Selected : QStyle::State_None);
      opt.widget = list;
      QImage img(opt.rect.size(), QImage::Format_ARGB32);
      img.fill(opt.palette.color(QPalette::Base));
      QPainter p(&img);
      delegate->paint(&p, opt, list->indexFromItem(row));
      p.end();
      return img;
    };
    auto lum = [](const QColor &c) {
      auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
      return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
    };
    auto ratio = [&](const QColor &ca, const QColor &cb) {
      const double l1 = lum(ca);
      const double l2 = lum(cb);
      return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
    };
    const QPalette pal = darkPalette();
    const QColor base = pal.color(QPalette::Base);
    const QColor accent = pal.color(QPalette::Highlight);
    const QRect starArea = ItemListDelegate::starRect(QRect(0, 0, 300, 44));

    for (bool starred : {false, true}) {
      for (bool selected : {false, true}) {
        const QImage img = render(starred, selected);
        const QColor bg = selected ? accent : base;
        const QColor want = starred ? starFillColor(pal, selected) : starOutlineColor(pal, selected);
        int hits = 0;
        for (int y = starArea.top(); y <= starArea.bottom(); ++y)
          for (int x = starArea.left(); x <= starArea.right(); ++x) {
            const QColor px(img.pixel(x, y));
            if (std::abs(px.red() - want.red()) <= 12 && std::abs(px.green() - want.green()) <= 12 &&
                std::abs(px.blue() - want.blue()) <= 12)
              ++hits;
          }
        QVERIFY2(hits > 4, qPrintable(QStringLiteral("star pixels %1 starred=%2 selected=%3 color=%4")
                                          .arg(hits).arg(starred).arg(selected).arg(want.name())));
        const double c = ratio(want, bg);
        QVERIFY2(c >= 2.0, qPrintable(QStringLiteral("star contrast %1 for %2 on %3").arg(c).arg(want.name(), bg.name())));
        if (starred && !selected)
          QCOMPARE(want, QColor(0xf2, 0xb6, 0x1e));
      }
    }
    QVERIFY(ratio(starFillColor(pal, true), accent) >= 2.0);
  }

  void readUnreadColors() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed.xml", "Example", "");
    const qint64 quiet = s.addFeed("https://example.org/feed.xml", "Quiet", "");
    QList<ParsedItem> items;
    for (int i = 0; i < 3; ++i) {
      ParsedItem p;
      p.guid = QString::number(i);
      p.title = QStringLiteral("Item %1").arg(i);
      p.content = "<p>Body</p>";
      p.link = QStringLiteral("https://example.com/%1").arg(i);
      items << p;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    s.storeItems(feed, items, now);
    ParsedItem q;
    q.guid = "q";
    q.title = "Quiet item";
    q.content = "<p>Body</p>";
    s.storeItems(quiet, {q}, now);
    for (const Item &it : s.items(ItemFilter::All))
      if (it.title == "Quiet item" || it.title == "Item 0")
        s.setRead(it.id, true);

    MainWindow w(&s);
    w.palette();
    w.resize(1200, 760);
    w.show();
    auto *list = w.findChild<QListWidget *>("itemList");
    auto *tree = w.findChild<QTreeWidget *>("feedTree");
    QVERIFY(list && tree);
    QVERIFY(dynamic_cast<ItemListDelegate *>(list->itemDelegate()));
    QVERIFY(dynamic_cast<FeedTreeDelegate *>(tree->itemDelegate()));

    QListWidgetItem *read = nullptr;
    QListWidgetItem *unread = nullptr;
    for (int i = 0; i < list->count(); ++i) {
      if (list->item(i)->text().startsWith("Item 0"))
        read = list->item(i);
      if (list->item(i)->text().startsWith("Item 1"))
        unread = list->item(i);
    }
    QVERIFY(read && unread);
    QCOMPARE(read->data(ReadRole).toBool(), true);
    QCOMPARE(unread->data(ReadRole).toBool(), false);
    QVERIFY(unread->font().bold());
    QVERIFY(!read->font().bold());

    // Paint rows through the delegate and inspect the pixels.
    auto *delegate = dynamic_cast<ItemListDelegate *>(list->itemDelegate());
    auto render = [&](QListWidgetItem *item, bool selected) {
      QStyleOptionViewItem opt;
      opt.initFrom(list);
      opt.palette = darkPalette();
      opt.rect = QRect(0, 0, 300, ItemListDelegate::rowHeight(list->font()));
      opt.state = QStyle::State_Enabled | (selected ? QStyle::State_Selected : QStyle::State_None);
      opt.widget = list;
      QImage img(opt.rect.size(), QImage::Format_ARGB32);
      img.fill(opt.palette.color(QPalette::Base));
      QPainter p(&img);
      delegate->paint(&p, opt, list->indexFromItem(item));
      p.end();
      return img;
    };
    auto countPixels = [](const QImage &img, const QColor &c, const QRect &area) {
      int n = 0;
      for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
          if (QColor(img.pixel(x, y)) == c)
            ++n;
      return n;
    };
    auto brightest = [](const QImage &img, const QRect &area) {
      int best = 0;
      for (int y = std::max(0, area.top()); y <= std::min(img.height() - 1, area.bottom()); ++y)
        for (int x = std::max(0, area.left()); x <= std::min(img.width() - 1, area.right()); ++x)
          best = std::max(best, QColor(img.pixel(x, y)).lightness());
      return best;
    };
    const QRect dotArea(0, 0, 14, ItemListDelegate::rowHeight(list->font()));
    const QRect textArea(14, 0, 286 - ItemListDelegate::kStarArea, ItemListDelegate::rowHeight(list->font())); // exclude the star column
    const QColor accent = darkPalette().color(QPalette::Highlight);

    const QImage unreadImg = render(unread, false);
    const QImage readImg = render(read, false);
    QVERIFY(countPixels(unreadImg, accent, dotArea) > 5);
    QCOMPARE(countPixels(readImg, accent, dotArea), 0);
    QVERIFY(countPixels(unreadImg, brightTextColor(darkPalette()), textArea) > 10);
    QCOMPARE(countPixels(readImg, brightTextColor(darkPalette()), textArea), 0);
    // Read titles are light gray: not the bright unread color, and lighter
    // than the old dim gray. Compare brightness, since glyph pixels are
    // antialiased and rarely match the pen color exactly.
    const QRect titleArea(textArea.left(), textArea.top(), textArea.width(), textArea.height() / 2);
    const QRect metaArea(textArea.left(), textArea.top() + textArea.height() / 2, textArea.width(),
                         textArea.height() / 2);
    const int readTitle = brightest(readImg, titleArea);
    const int unreadTitle = brightest(unreadImg, titleArea);
    QVERIFY2(readTitle > dimColor(darkPalette()).lightness() + 15,
             qPrintable(QStringLiteral("read title lightness %1").arg(readTitle)));
    QVERIFY2(readTitle < unreadTitle - 15,
             qPrintable(QStringLiteral("read %1 unread %2").arg(readTitle).arg(unreadTitle)));
    // The meta line is drawn, and it is more muted than the read title.
    const int readMeta = brightest(readImg, metaArea);
    QVERIFY2(readMeta > 60, qPrintable(QStringLiteral("meta lightness %1").arg(readMeta)));
    QVERIFY2(readMeta < readTitle - 15, qPrintable(QStringLiteral("meta %1 title %2").arg(readMeta).arg(readTitle)));

    // Selected rows: text is readable on the highlight, for read and unread rows.
    for (QListWidgetItem *item : {read, unread}) {
      const QImage sel = render(item, true);
      {
        QStyleOptionViewItem probe;
        probe.initFrom(list);
        probe.palette = darkPalette();
        probe.rect = QRect(0, 0, 300, ItemListDelegate::rowHeight(list->font()));
        probe.state = QStyle::State_Enabled | QStyle::State_Selected;
        probe.widget = list;
        qWarning() << "probe state" << probe.state << "features" << probe.features << "bg" << probe.backgroundBrush
                   << "hl" << probe.palette.color(QPalette::Highlight) << "row" << list->indexFromItem(item).row()
                   << "selected" << item->isSelected() << "dpr" << sel.devicePixelRatio();
      }
      int highlight = 0;
      QHash<QRgb, int> textColors;
      for (int y = 0; y < sel.height() - 1; ++y) // skip the divider on the last row
        for (int x = textArea.left(); x < textArea.right(); ++x) {
          const QColor c(sel.pixel(x, y));
          // Styles may shade the selection slightly, so accept near matches.
          if (qAbs(c.red() - accent.red()) + qAbs(c.green() - accent.green()) + qAbs(c.blue() - accent.blue()) <= 12)
            ++highlight;
          else
            textColors[c.rgb()]++;
        }
      QVERIFY2(highlight > 1000, qPrintable(QStringLiteral("highlight %1 size %2x%3 center %4 corner %5 accent %6 style %7 alt %8")
                                               .arg(highlight).arg(sel.width()).arg(sel.height())
                                               .arg(QColor(sel.pixel(150, sel.height() / 2)).name(), QColor(sel.pixel(150, 1)).name(),
                                                    accent.name(), list->style()->name())
                                               .arg(list->alternatingRowColors())));
      QRgb best = 0;
      int bestN = 0;
      for (auto it = textColors.begin(); it != textColors.end(); ++it) {
        const QColor cand(it.key());
        // Shades of the highlight itself (selection fill, star outline) are not text.
        const bool nearHighlight = qAbs(cand.red() - accent.red()) < 40 && cand.green() > cand.red() + 60 &&
                                   cand.blue() > cand.red() + 60;
        if (it.value() > bestN && cand != darkPalette().color(QPalette::Base) && !nearHighlight) {
          bestN = it.value();
          best = it.key();
        }
      }
      QVERIFY(bestN > 10);
      // Contrast ratio against the highlight.
      const QColor fg(best);
      auto lum = [](const QColor &c) {
        auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
      };
      const double l1 = lum(fg);
      const double l2 = lum(accent);
      const double ratio = (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
      QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("contrast %1 for %2").arg(ratio).arg(fg.name())));
    }

    // Feed tree roles: unread counts, and zero for quiet feeds.
    bool sawExample = false;
    bool sawQuiet = false;
    bool sawAll = false;
    std::function<void(QTreeWidgetItem *)> walk = [&](QTreeWidgetItem *n) {
      if (n->data(0, LabelRole).toString() == "Example") {
        sawExample = true;
        QCOMPARE(n->data(0, UnreadCountRole).toInt(), 2);
      } else if (n->data(0, LabelRole).toString() == "Quiet") {
        sawQuiet = true;
        QCOMPARE(n->data(0, UnreadCountRole).toInt(), 0);
      } else if (n->data(0, LabelRole).toString() == "All Items") {
        sawAll = true;
        QCOMPARE(n->data(0, UnreadCountRole).toInt(), 2);
      }
      for (int i = 0; i < n->childCount(); ++i)
        walk(n->child(i));
    };
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
      walk(tree->topLevelItem(i));
    QVERIFY(sawExample && sawQuiet && sawAll);

    // Feed tree painting: the count is in the accent color.
    QTreeWidgetItem *example = nullptr;
    std::function<void(QTreeWidgetItem *)> find = [&](QTreeWidgetItem *n) {
      if (n->data(0, LabelRole).toString() == "Example")
        example = n;
      for (int i = 0; i < n->childCount(); ++i)
        find(n->child(i));
    };
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
      find(tree->topLevelItem(i));
    QVERIFY(example);
    QStyleOptionViewItem opt;
    opt.initFrom(tree);
    opt.palette = darkPalette();
    opt.rect = QRect(0, 0, 220, 24);
    opt.state = QStyle::State_Enabled;
    opt.widget = tree;
    QImage img(opt.rect.size(), QImage::Format_ARGB32);
    img.fill(opt.palette.color(QPalette::Base));
    QPainter p(&img);
    tree->itemDelegate()->paint(&p, opt, tree->indexFromItem(example));
    p.end();
    QVERIFY(countPixels(img, accent, img.rect()) > 3);
  }
  void metaLineElisionKeepsDate() {
    const QFont meta = ItemListDelegate::metaFont(QFont());
    const QFontMetrics fm(meta);
    const QString feed = QStringLiteral("The Aviationist (military aviation)");
    const QString date = QStringLiteral("2027-01-02 07:13");
    const QString full = feed + QStringLiteral(" · ") + date;

    // Wide enough: nothing is elided.
    QCOMPARE(metaLineText(feed, date, fm, fm.horizontalAdvance(full) + 4), full);

    // Too narrow: the feed name is elided in the middle, the date stays whole.
    for (int width = fm.horizontalAdvance(full) - 1; width > fm.horizontalAdvance(date) + 12; width -= 7) {
      const QString line = metaLineText(feed, date, fm, width);
      QVERIFY2(line.endsWith(date), qPrintable(QStringLiteral("width %1: '%2'").arg(width).arg(line)));
      // Normally the elided feed name (with an ellipsis) is kept; when not even
      // an ellipsis fits next to the date, only the date is shown.
      QVERIFY2(line.contains(QChar(0x2026)) || line == date,
               qPrintable(QStringLiteral("width %1: '%2'").arg(width).arg(line)));
      QVERIFY(fm.horizontalAdvance(line) <= width);
      // Middle elision keeps the start of the feed name until only the
      // ellipsis fits.
      if (line != date) {
        const QString shownFeed = line.left(line.size() - date.size() - 3);
        QVERIFY(shownFeed.startsWith(feed.left(1)) || shownFeed.trimmed() == QString(QChar(0x2026)));
      }
    }
    // No date: the feed name alone is elided in the middle.
    const QString noDate = metaLineText(feed, QString(), fm, fm.horizontalAdvance(feed) / 2);
    QVERIFY(noDate.contains(QChar(0x2026)));
    QVERIFY(noDate.startsWith(feed.left(2)));
    QVERIFY(noDate.endsWith(feed.right(2)));
  }

  void metaLineAlwaysPresentAndRowsEqualHeight() {
    QTemporaryDir dir;
    Store s;
    QVERIFY(s.open(dir.filePath("zfeed.db")));
    const qint64 feed = s.addFeed("https://example.com/feed.xml", "The Aviationist (military aviation)", "");
    const qint64 unnamed = s.addFeed("https://example.org/unnamed.xml", "", "");
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QList<ParsedItem> items;
    const QStringList titles = {QStringLiteral("Short"),
                                QStringLiteral("A very long title that would have wrapped onto a second or third line "
                                               "in earlier versions of the item list, making row heights uneven"),
                                QStringLiteral("Medium length title")};
    for (int i = 0; i < titles.size(); ++i) {
      ParsedItem p;
      p.guid = QString::number(i);
      p.title = titles[i];
      p.content = "<p>Body</p>";
      p.published = now - i * 3600;
      items << p;
    }
    s.storeItems(feed, items, now);
    ParsedItem u;
    u.guid = "u";
    u.title = "From a feed without a title";
    u.content = "<p>Body</p>";
    s.storeItems(unnamed, {u}, now);
    for (const Item &it : s.items(ItemFilter::All))
      if (it.title == "Short")
        s.setRead(it.id, true);

    MainWindow w(&s);
    w.resize(1200, 760);
    w.show();
    auto *list = w.findChild<QListWidget *>("itemList");
    QVERIFY(list);
    auto *delegate = dynamic_cast<ItemListDelegate *>(list->itemDelegate());
    QVERIFY(delegate);
    QVERIFY(list->count() >= 4);

    const int expected = ItemListDelegate::rowHeight(list->font());
    QVERIFY(expected > 0);
    QSet<int> heights;
    for (int i = 0; i < list->count(); ++i) {
      QListWidgetItem *row = list->item(i);
      const QModelIndex idx = list->indexFromItem(row);
      // Structured roles are always set, and the feed name is never empty.
      QVERIFY(idx.data(TitleRole).isValid());
      QVERIFY(!idx.data(FeedNameRole).toString().isEmpty());
      QVERIFY(!idx.data(DateTextRole).toString().isEmpty());
      heights << list->visualItemRect(row).height();
      QStyleOptionViewItem opt;
      opt.initFrom(list);
      opt.font = list->font();
      QCOMPARE(delegate->sizeHint(opt, idx).height(), expected);
    }
    QCOMPARE(heights.size(), 1);
    QCOMPARE(*heights.begin(), expected);

    // Paint each row at a narrow width and check that the meta line is drawn
    // in the muted meta color, with the date kept.
    auto brightest = [](const QImage &img, const QRect &area) {
      int best = 0;
      for (int y = std::max(0, area.top()); y <= std::min(img.height() - 1, area.bottom()); ++y)
        for (int x = std::max(0, area.left()); x <= std::min(img.width() - 1, area.right()); ++x)
          best = std::max(best, QColor(img.pixel(x, y)).lightness());
      return best;
    };
    const QFontMetrics mfm(ItemListDelegate::metaFont(list->font()));
    const int titleH = QFontMetrics(ItemListDelegate::titleFont(list->font(), true)).height();
    for (int i = 0; i < list->count(); ++i) {
      QListWidgetItem *row = list->item(i);
      const QModelIndex idx = list->indexFromItem(row);
      for (int width : {360, 220}) {
        QStyleOptionViewItem opt;
        opt.initFrom(list);
        opt.palette = darkPalette();
        opt.rect = QRect(0, 0, width, expected);
        opt.state = QStyle::State_Enabled;
        opt.widget = list;
        QImage img(opt.rect.size(), QImage::Format_ARGB32);
        img.fill(opt.palette.color(QPalette::Base));
        QPainter painter(&img);
        delegate->paint(&painter, opt, idx);
        painter.end();
        const int metaTop = 6 + titleH + 2;
        const QRect metaArea(ItemListDelegate::kDotArea, metaTop, width - ItemListDelegate::kDotArea - ItemListDelegate::kStarArea,
                             mfm.height());
        QVERIFY2(brightest(img, metaArea) > 60,
                 qPrintable(QStringLiteral("row %1 width %2: no meta line").arg(i).arg(width)));
      }
    }
  }

};

QTEST_MAIN(TstArticle)
#include "tst_article.moc"
