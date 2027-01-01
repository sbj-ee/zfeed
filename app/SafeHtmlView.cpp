#include "SafeHtmlView.hpp"

#include "HtmlSanitizer.hpp"

#include <QDesktopServices>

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
  const QString safe = html::sanitize(html, &m_blocked, false);
  setHtml(safe);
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
