#pragma once

#include <QPalette>
#include <QString>
#include <QUrl>

namespace zfeed::article {

// True when the body is HTML rather than plain text. A body counts as HTML
// when it contains a tag with a known HTML element name, so plain-text mail
// that writes addresses as <user@example.com> is still plain text.
bool looksLikeHtml(const QString &body);

// True when plain text is laid out in columns: several lines with runs of
// two or more spaces between words, tab characters, or ASCII table rules.
bool looksTabular(const QString &text);

// Turns bare http(s) URLs, www. addresses and email addresses in the text
// nodes of sanitized HTML into links. Text already inside <a>, and anything
// inside a tag, is left alone. Trailing sentence
// punctuation and unbalanced closing brackets are not part of the link.
QString linkify(const QString &html);

// The article body as HTML for the reader: plain text keeps its line breaks
// and spacing (monospace when tabular), HTML is sanitized as before, and
// bare URLs and email addresses become links.
QString renderBody(const QString &body, int *blockedImages = nullptr);

// Header above the article: title, feed, author, date, and an
// "Open original" link when the item has an http(s) URL.
QString renderHeader(const QString &title, const QString &feedTitle, const QString &author, const QString &when,
                     const QString &link, const QPalette &palette,
                     bool starred = false);

// Document style sheet for the reader, with link colors chosen for the
// palette (dark or light).
QString styleSheet(const QPalette &palette);

} // namespace zfeed::article
