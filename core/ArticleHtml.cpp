#include "ArticleHtml.hpp"

#include "HtmlSanitizer.hpp"

#include <QRegularExpression>
#include <QSet>

namespace zfeed::article {

namespace {

const QSet<QString> &htmlTags() {
  static const QSet<QString> tags = {
      QStringLiteral("a"),          QStringLiteral("abbr"),       QStringLiteral("article"),
      QStringLiteral("aside"),      QStringLiteral("b"),          QStringLiteral("big"),
      QStringLiteral("blockquote"), QStringLiteral("br"),         QStringLiteral("center"),
      QStringLiteral("cite"),       QStringLiteral("code"),       QStringLiteral("dd"),
      QStringLiteral("del"),        QStringLiteral("details"),    QStringLiteral("dfn"),
      QStringLiteral("div"),        QStringLiteral("dl"),         QStringLiteral("dt"),
      QStringLiteral("em"),         QStringLiteral("figcaption"), QStringLiteral("figure"),
      QStringLiteral("font"),       QStringLiteral("footer"),     QStringLiteral("h1"),
      QStringLiteral("h2"),         QStringLiteral("h3"),         QStringLiteral("h4"),
      QStringLiteral("h5"),         QStringLiteral("h6"),         QStringLiteral("header"),
      QStringLiteral("hr"),         QStringLiteral("i"),          QStringLiteral("img"),
      QStringLiteral("ins"),        QStringLiteral("kbd"),        QStringLiteral("li"),
      QStringLiteral("main"),       QStringLiteral("mark"),       QStringLiteral("nav"),
      QStringLiteral("ol"),         QStringLiteral("p"),          QStringLiteral("pre"),
      QStringLiteral("q"),          QStringLiteral("s"),          QStringLiteral("samp"),
      QStringLiteral("section"),    QStringLiteral("small"),      QStringLiteral("span"),
      QStringLiteral("strike"),     QStringLiteral("strong"),     QStringLiteral("sub"),
      QStringLiteral("summary"),    QStringLiteral("sup"),        QStringLiteral("table"),
      QStringLiteral("tbody"),      QStringLiteral("td"),         QStringLiteral("tfoot"),
      QStringLiteral("th"),         QStringLiteral("thead"),      QStringLiteral("tr"),
      QStringLiteral("tt"),         QStringLiteral("u"),          QStringLiteral("ul"),
      QStringLiteral("var"),
      // Dropped by the sanitizer, but their presence still means HTML.
      QStringLiteral("body"),       QStringLiteral("html"),       QStringLiteral("iframe"),
      QStringLiteral("script"),     QStringLiteral("style")};
  return tags;
}

QString cssColor(const QColor &c) { return c.name(QColor::HexRgb); }

bool darkPalette(const QPalette &p) { return p.color(QPalette::Base).lightness() < 128; }

QColor blend(const QColor &a, const QColor &b, double partA) {
  return QColor::fromRgbF(a.redF() * partA + b.redF() * (1 - partA), a.greenF() * partA + b.greenF() * (1 - partA),
                          a.blueF() * partA + b.blueF() * (1 - partA));
}

// Trims trailing punctuation that belongs to the sentence, not the URL, and
// closing brackets that have no opening partner inside the match.
qsizetype trimmedLength(QStringView m) {
  qsizetype n = m.size();
  while (n > 0) {
    const QChar c = m.at(n - 1);
    if (QStringLiteral(".!,;:?'\"").contains(c)) {
      --n;
      continue;
    }
    QChar open;
    if (c == QLatin1Char(')'))
      open = QLatin1Char('(');
    else if (c == QLatin1Char(']'))
      open = QLatin1Char('[');
    else if (c == QLatin1Char('}'))
      open = QLatin1Char('{');
    else if (c == QLatin1Char('>'))
      open = QLatin1Char('<');
    if (!open.isNull()) {
      int depth = 0;
      for (qsizetype i = 0; i < n - 1; ++i) {
        if (m.at(i) == open)
          ++depth;
        else if (m.at(i) == c)
          --depth;
      }
      if (depth <= 0) {
        --n;
        continue;
      }
    }
    break;
  }
  return n;
}

QString linkifyText(const QString &text) {
  // The text is already escaped, so &amp; may appear inside URLs.
  static const QRegularExpression re(
      QStringLiteral("(?<![\\w@.-])(?:(?<url>(?:https?://|www\\.)[^\\s<>\"]+)|(?<mail>[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+"
                     "(?:\\.[A-Za-z0-9-]+)*\\.[A-Za-z]{2,}))"),
      QRegularExpression::CaseInsensitiveOption);
  QString out;
  qsizetype last = 0;
  for (auto it = re.globalMatch(text); it.hasNext();) {
    const auto m = it.next();
    const QString matched = m.captured(0);
    const qsizetype len = trimmedLength(matched);
    if (len <= 0)
      continue;
    const QString shown = matched.left(len);
    QString href;
    if (!m.captured(QStringLiteral("url")).isEmpty()) {
      QString bare = shown;
      bare.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
      if (bare.startsWith(QLatin1String("www."), Qt::CaseInsensitive))
        bare.prepend(QStringLiteral("http://"));
      href = QString(bare.toHtmlEscaped()).replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    } else {
      href = QStringLiteral("mailto:") + shown;
    }
    out += QStringView(text).mid(last, m.capturedStart() - last);
    out += QStringLiteral("<a href=\"") + href + QStringLiteral("\">") + shown + QStringLiteral("</a>");
    last = m.capturedStart() + len;
  }
  out += QStringView(text).mid(last);
  return out;
}

QString plainTextToHtml(const QString &text) {
  QString t = text;
  t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  // Expand tabs to 8-column stops so columns lined up with tabs stay lined up.
  QString expanded;
  int col = 0;
  for (const QChar c : t) {
    if (c == QLatin1Char('\t')) {
      const int n = 8 - col % 8;
      expanded += QString(n, QLatin1Char(' '));
      col += n;
    } else {
      expanded += c;
      col = c == QLatin1Char('\n') ? 0 : col + 1;
    }
  }
  QString escaped = expanded.toHtmlEscaped();
  escaped = linkifyText(escaped);
  if (looksTabular(text))
    return QStringLiteral("<pre class=\"plain tabular\">") + escaped + QStringLiteral("</pre>");
  // Keep line breaks and runs of spaces without forcing a monospace font.
  escaped.replace(QLatin1Char('\n'), QStringLiteral("<br />"));
  return QStringLiteral("<div class=\"plain\" style=\"white-space: pre-wrap;\">") + escaped +
         QStringLiteral("</div>");
}

} // namespace

bool looksLikeHtml(const QString &body) {
  static const QRegularExpression tag(QStringLiteral("<\\/?([A-Za-z][A-Za-z0-9]*)(?:[\\s/>]|$)"));
  for (auto it = tag.globalMatch(body); it.hasNext();) {
    if (htmlTags().contains(it.next().captured(1).toLower()))
      return true;
  }
  return false;
}

bool looksTabular(const QString &text) {
  if (text.contains(QLatin1Char('\t')))
    return true;
  static const QRegularExpression innerGap(QStringLiteral("\\S {2,}\\S"));
  static const QRegularExpression rule(QStringLiteral("^\\s*[-=+|_]{3,}[-=+|\\s]*$"));
  static const QRegularExpression columns(QStringLiteral("^\\s*\\S+(?: {2,}\\S+){2,}\\s*$"));
  int gapLines = 0;
  int columnLines = 0;
  int ruleLines = 0;
  const QStringList lines = text.split(QLatin1Char('\n'));
  for (const QString &line : lines) {
    if (innerGap.match(line).hasMatch())
      ++gapLines;
    if (columns.match(line).hasMatch())
      ++columnLines;
    if (rule.match(line).hasMatch())
      ++ruleLines;
  }
  return columnLines >= 2 || gapLines >= 3 || ruleLines >= 1;
}

QString linkify(const QString &html) {
  QString out;
  out.reserve(html.size() + html.size() / 8);
  int anchorDepth = 0;
  qsizetype i = 0;
  while (i < html.size()) {
    const qsizetype lt = html.indexOf(QLatin1Char('<'), i);
    const qsizetype textEnd = lt < 0 ? html.size() : lt;
    const QString text = html.mid(i, textEnd - i);
    out += anchorDepth > 0 ? text : linkifyText(text);
    if (lt < 0)
      break;
    // Find the end of the tag, honoring quotes.
    qsizetype j = lt + 1;
    QChar quote;
    while (j < html.size()) {
      const QChar c = html.at(j);
      if (!quote.isNull()) {
        if (c == quote)
          quote = QChar();
      } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
        quote = c;
      } else if (c == QLatin1Char('>')) {
        break;
      }
      ++j;
    }
    const qsizetype tagEnd = j < html.size() ? j + 1 : html.size();
    const QString tag = html.mid(lt, tagEnd - lt);
    static const QRegularExpression name(QStringLiteral("^<\\s*(/?)\\s*([A-Za-z][A-Za-z0-9]*)"));
    const auto m = name.match(tag);
    if (m.hasMatch() && m.captured(2).compare(QLatin1String("a"), Qt::CaseInsensitive) == 0) {
      if (m.captured(1).isEmpty()) {
        if (!tag.endsWith(QLatin1String("/>")))
          ++anchorDepth;
      } else if (anchorDepth > 0) {
        --anchorDepth;
      }
    }
    out += tag;
    i = tagEnd;
  }
  return out;
}

QString renderBody(const QString &body, int *blockedImages) {
  if (blockedImages)
    *blockedImages = 0;
  if (!looksLikeHtml(body))
    return plainTextToHtml(body);
  return linkify(html::sanitize(body, blockedImages, false));
}

QString renderHeader(const QString &title, const QString &feedTitle, const QString &author, const QString &when,
                     const QString &link, const QPalette &palette,
                     bool starred) {
  const QColor muted = blend(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.62);
  const QString star = starred ? QStringLiteral("\u2605") : QStringLiteral("\u2606");
  const QString starColor = starred ? QStringLiteral("#f2b61e") : cssColor(muted);
  QString html = QStringLiteral("<h2 class=\"title\"><a class=\"favorite\" href=\"zfeed:favorite\" "
                                "style=\"color:%1; text-decoration:none;\" title=\"%2\">%3</a> %4</h2>")
                     .arg(starColor, starred ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"),
                          star, title.toHtmlEscaped());
  html += QStringLiteral("<p class=\"meta\" style=\"color:%1\">%2").arg(cssColor(muted), feedTitle.toHtmlEscaped());
  if (!author.isEmpty())
    html += QStringLiteral(" · ") + author.toHtmlEscaped();
  if (!when.isEmpty())
    html += QStringLiteral(" · ") + when.toHtmlEscaped();
  const QUrl url(link);
  const QString scheme = url.scheme().toLower();
  if (url.isValid() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"))) {
    QString href = link;
    href.replace(QLatin1Char('"'), QStringLiteral("%22"));
    html += QStringLiteral(" · <a class=\"original\" href=\"%1\">Open original</a>").arg(href.toHtmlEscaped());
  }
  html += QStringLiteral("</p>");
  return html;
}

QString styleSheet(const QPalette &palette) {
  const bool dark = darkPalette(palette);
  const QString link = dark ? QStringLiteral("#6cb6ff") : QStringLiteral("#0b57d0");
  const QString codeBg = cssColor(blend(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.08));
  return QStringLiteral("a { color: %1; }"
                        "p, li { line-height: 140%; }"
                        "p { margin-top: 10px; margin-bottom: 10px; }"
                        "h1, h2, h3, h4 { margin-top: 16px; margin-bottom: 8px; }"
                        "h2.title { margin-top: 0px; }"
                        "blockquote { margin-left: 12px; margin-right: 12px; }"
                        "blockquote p { color: %2; }"
                        "pre { font-family: monospace; background-color: %3; margin-top: 8px; margin-bottom: 8px; "
                        "white-space: pre; }"
                        "code, tt { font-family: monospace; }"
                        "li { margin-top: 3px; margin-bottom: 3px; }")
      .arg(link, cssColor(blend(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.8)), codeBg);
}

} // namespace zfeed::article
