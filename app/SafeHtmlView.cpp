#include "SafeHtmlView.hpp"

#include "ArticleHtml.hpp"
#include "HtmlSanitizer.hpp"

#include <QDesktopServices>
#include <QResizeEvent>
#include <QTextDocument>

namespace zfeed {

SafeHtmlView::SafeHtmlView(QWidget *parent) : QTextBrowser(parent) {
  setObjectName(QStringLiteral("reader"));
  setOpenLinks(false);
  setOpenExternalLinks(false);
  setReadOnly(true);
  connect(this, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
    const QUrl resolved = m_base.isValid() ? m_base.resolved(url) : url;
    emit linkActivated(resolved);
  });
}

void SafeHtmlView::showHtml(const QString &html, const QUrl &base) {
  m_base = base;
  m_blocked = 0;
  // renderBody() sanitizes HTML bodies with the same rules; plain text is escaped.
  setRendered(article::renderBody(html, &m_blocked));
}

void SafeHtmlView::setRendered(const QString &html) {
  m_rendered = html;
  document()->setDefaultStyleSheet(article::styleSheet(palette()));
  setHtml(html);
  updateMargins();
}

void SafeHtmlView::showArticle(const QString &headerHtml, const QString &body, const QUrl &base) {
  m_base = base;
  m_blocked = 0;
  // Render the body on its own, so the header's tags don't make a plain-text
  // body look like HTML.
  setRendered(headerHtml + article::renderBody(body, &m_blocked));
}

void SafeHtmlView::updateMargins() {
  // Keep lines at a readable length on wide windows.
  const int extra = qMax(0, width() - kReadableWidth - 2 * kBaseMargin);
  setViewportMargins(kBaseMargin + extra / 2, kBaseMargin / 2, kBaseMargin + extra - extra / 2, kBaseMargin / 2);
}

void SafeHtmlView::resizeEvent(QResizeEvent *event) {
  QTextBrowser::resizeEvent(event);
  updateMargins();
}

QVariant SafeHtmlView::loadResource(int type, const QUrl &name) {
  Q_UNUSED(type);
  // Only inline data: images. Returning a null QVariant would make
  // QTextDocument read the file from disk itself.
  if (name.scheme().compare(QLatin1String("data"), Qt::CaseInsensitive) == 0)
    return html::dataImage(name);
  ++m_blocked;
  return html::blockedResource();
}

} // namespace zfeed
