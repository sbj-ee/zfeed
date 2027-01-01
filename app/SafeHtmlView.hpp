#pragma once

#include <QTextBrowser>

namespace zfeed {

// Reader for untrusted feed HTML, based on zmail's SafeHtmlView.
// QTextBrowser has no JavaScript engine. Nothing is loaded from disk, and
// remote images are not loaded. Links are never followed here; the window
// opens http(s) links in the browser.
class SafeHtmlView : public QTextBrowser {
  Q_OBJECT
public:
  explicit SafeHtmlView(QWidget *parent = nullptr);
  void showHtml(const QString &html, const QUrl &base);
  int blockedImages() const { return m_blocked; }

signals:
  void linkActivated(const QUrl &url);

protected:
  QVariant loadResource(int type, const QUrl &name) override;

private:
  int m_blocked = 0;
  QUrl m_base;
};

} // namespace zfeed
