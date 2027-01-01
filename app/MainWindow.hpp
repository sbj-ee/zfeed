#pragma once

#include "Fetcher.hpp"
#include "Store.hpp"

#include <QMainWindow>

class QEvent;

class QLabel;
class QListWidget;
class QListWidgetItem;
class QSplitter;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class QAction;

namespace zfeed {

class SafeHtmlView;
class Updater;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  explicit MainWindow(Store *store, QWidget *parent = nullptr);

  Store *store() const { return m_store; }
  Fetcher *fetcher() { return m_fetcher; }
  Updater *updater() { return m_updater; }

  // Used by the first-run prompt and tests.
  void showFirstRunPromptIfNeeded();
  bool addFeedUrl(const QString &url, QString *error = nullptr);
  int importOpmlFile(const QString &path, QString *error = nullptr);
  void reloadAll();
  void selectItem(qint64 itemId);
  int hiddenCount() const;
  QString hiddenCounterText() const;

public slots:
  void addFeedDialog();
  void importOpmlDialog();
  void refreshAll();
  void showHiddenDialog();
  void showRulesDialog();
  void markAllRead();
  void removeSelectedFeed();
  void openCurrentInBrowser();
  void toggleUnreadOnly();
  void nextUnread();
  void toggleFavorite(qint64 itemId);

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  void buildUi();
  void buildMenus();
  void updateEmptyHint();
  void reloadFeeds();
  void reloadItems();
  void showItem(qint64 id);
  void updateStatus();
  void updateTitle();
  void onFeedSelection();
  void onItemSelection();
  void openLink(const QUrl &url);
  void updateFavoriteAction();
  QString currentKind() const;
  qint64 currentFeedId() const;
  QString currentFolder() const;

  Store *m_store = nullptr;
  Fetcher *m_fetcher = nullptr;
  Updater *m_updater = nullptr;
  QTreeWidget *m_feeds = nullptr;
  QListWidget *m_items = nullptr;
  SafeHtmlView *m_reader = nullptr;
  QLabel *m_hiddenLabel = nullptr;
  QLabel *m_statusLabel = nullptr;
  QLabel *m_emptyHint = nullptr;
  QTimer *m_timer = nullptr;
  QAction *m_unreadOnly = nullptr;
  QAction *m_favorite = nullptr;
  qint64 m_currentItem = 0;
  bool m_loading = false;
};

} // namespace zfeed
