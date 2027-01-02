#include "MainWindow.hpp"
#include "ReadStateDelegate.hpp"

#include "ArticleHtml.hpp"

#include "FeedParser.hpp"
#include "Rules.hpp"
#include "SafeHtmlView.hpp"
#include "Updater.hpp"
#include "version.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QEvent>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPalette>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace zfeed {

namespace {
enum Roles { IdRole = Qt::UserRole + 1, KindRole, FolderRole };

QString displayTitle(const Feed &f) { return f.title.isEmpty() ? f.url : f.title; }

QString when(qint64 secs) {
  if (secs <= 0)
    return {};
  return QDateTime::fromSecsSinceEpoch(secs).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}
} // namespace

MainWindow::MainWindow(Store *store, QWidget *parent) : QMainWindow(parent), m_store(store) {
  m_fetcher = new Fetcher(m_store, this);
  m_fetcher->setUserAgent(QByteArray("zfeed/") + kVersionString + " (+https://github.com/sbj-ee/zfeed)");
  m_updater = new Updater(this, this);
  buildUi();
#ifndef Q_OS_MACOS
  // Keep the menu bar inside the window on Linux. When a global-menu service
  // (com.canonical.AppMenu.Registrar) is on the session bus, Qt otherwise moves
  // the menu bar out of the window, and desktops that do not show global menus
  // then show no menu bar at all.
  menuBar()->setNativeMenuBar(false);
#endif
  buildMenus();
  resize(1200, 760);

  connect(m_fetcher, &Fetcher::feedUpdated, this, [this](qint64, int, int) { reloadAll(); });
  connect(m_fetcher, &Fetcher::feedFailed, this, [this](qint64, const QString &) { reloadFeeds(); updateStatus(); });
  connect(m_fetcher, &Fetcher::refreshFinished, this, [this] {
    m_store->applyRetention(QDateTime::currentSecsSinceEpoch());
    reloadAll();
    statusBar()->showMessage(QStringLiteral("Refresh finished."), 4000);
  });
  connect(m_fetcher, &Fetcher::busyChanged, this, [this](bool busy) {
    if (busy)
      statusBar()->showMessage(QStringLiteral("Refreshing…"));
  });
  connect(m_updater, &Updater::restartRequested, this, [this] {
    Updater::setRestartPending(true);
    close();
    QApplication::quit();
  });

  m_timer = new QTimer(this);
  m_timer->setInterval(60 * 1000);
  connect(m_timer, &QTimer::timeout, this, [this] { m_fetcher->refreshAll(false); });
  m_timer->start();

  reloadAll();
  updateTitle();
  if (!qEnvironmentVariableIsSet("ZFEED_NO_STARTUP_NETWORK")) {
    QTimer::singleShot(1500, this, [this] { m_fetcher->refreshAll(false); });
    m_updater->scheduleStartupCheck();
  } else {
    m_timer->stop();
  }
}

void MainWindow::buildUi() {
  auto *split = new QSplitter(Qt::Horizontal, this);
  m_feeds = new QTreeWidget(split);
  m_feeds->setObjectName(QStringLiteral("feedTree"));
  m_feeds->setHeaderHidden(true);
  m_feeds->setColumnCount(1);
  m_items = new QListWidget(split);
  m_items->setObjectName(QStringLiteral("itemList"));
  // Every row is drawn as one title line plus one meta line by the delegate,
  // so titles never wrap and long lines are elided instead of scrolling.
  m_items->setWordWrap(false);
  m_items->setTextElideMode(Qt::ElideRight);
  m_items->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_items->setUniformItemSizes(true);
  m_items->setAlternatingRowColors(true);
  {
    // Faint alternating rows: a small step away from the base color.
    QPalette pal = m_items->palette();
    const QColor base = pal.color(QPalette::Base);
    const QColor text = pal.color(QPalette::Text);
    const auto mixc = [](int a, int b) { return a + (b - a) * 5 / 100; };
    pal.setColor(QPalette::AlternateBase, QColor(mixc(base.red(), text.red()), mixc(base.green(), text.green()),
                                                 mixc(base.blue(), text.blue())));
    m_items->setPalette(pal);
  }
  auto *itemDelegate = new ItemListDelegate(m_items);
  m_items->setItemDelegate(itemDelegate);
  connect(itemDelegate, &ItemListDelegate::starClicked, this, &MainWindow::toggleFavorite);
  m_feeds->setItemDelegate(new FeedTreeDelegate(m_feeds));
  m_reader = new SafeHtmlView(split);
  m_emptyHint = new QLabel(QStringLiteral("No feeds yet, use File > Import OPML or Add Feed"), m_items->viewport());
  m_emptyHint->setObjectName(QStringLiteral("emptyHint"));
  m_emptyHint->setAlignment(Qt::AlignCenter);
  m_emptyHint->setWordWrap(true);
  m_emptyHint->setContentsMargins(12, 12, 12, 12);
  m_emptyHint->setAttribute(Qt::WA_TransparentForMouseEvents);
  {
    // Muted, but readable: halfway between the text and the background.
    QPalette pal = m_emptyHint->palette();
    const QColor fg = pal.color(QPalette::Active, QPalette::Text);
    const QColor bg = pal.color(QPalette::Active, QPalette::Base);
    pal.setColor(QPalette::WindowText, QColor((fg.red() + bg.red()) / 2, (fg.green() + bg.green()) / 2,
                                             (fg.blue() + bg.blue()) / 2));
    m_emptyHint->setPalette(pal);
  }
  m_emptyHint->hide();
  m_items->viewport()->installEventFilter(this);
  split->addWidget(m_feeds);
  split->addWidget(m_items);
  split->addWidget(m_reader);
  split->setStretchFactor(0, 2);
  split->setStretchFactor(1, 3);
  split->setStretchFactor(2, 5);
  split->setSizes({240, 360, 600});
  setCentralWidget(split);

  m_statusLabel = new QLabel(this);
  m_statusLabel->setObjectName(QStringLiteral("statusText"));
  statusBar()->addWidget(m_statusLabel, 1);
  m_hiddenLabel = new QLabel(this);
  m_hiddenLabel->setObjectName(QStringLiteral("hiddenCounter"));
  m_hiddenLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
  statusBar()->addPermanentWidget(m_hiddenLabel);
  connect(m_hiddenLabel, &QLabel::linkActivated, this, [this] { showHiddenDialog(); });

  connect(m_feeds, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onFeedSelection);
  connect(m_items, &QListWidget::itemSelectionChanged, this, &MainWindow::onItemSelection);
  connect(m_reader, &SafeHtmlView::linkActivated, this, &MainWindow::openLink);
}

void MainWindow::buildMenus() {
  auto *file = menuBar()->addMenu(QStringLiteral("&File"));
  auto *add = file->addAction(QStringLiteral("&Add Feed…"), this, &MainWindow::addFeedDialog);
  add->setShortcut(QKeySequence(QStringLiteral("Ctrl+N")));
  add->setObjectName(QStringLiteral("addFeed"));
  auto *imp = file->addAction(QStringLiteral("&Import OPML…"), this, &MainWindow::importOpmlDialog);
  imp->setObjectName(QStringLiteral("importOpml"));
  imp->setShortcut(QKeySequence::Open);
  file->addSeparator();
  auto *quit = file->addAction(QStringLiteral("&Quit"), this, &QWidget::close);
  quit->setShortcut(QKeySequence::Quit);

  auto *feed = menuBar()->addMenu(QStringLiteral("F&eed"));
  auto *refresh = feed->addAction(QStringLiteral("&Refresh All"), this, &MainWindow::refreshAll);
  refresh->setShortcut(QKeySequence(QStringLiteral("F5")));
  refresh->setObjectName(QStringLiteral("refreshAll"));
  feed->addAction(QStringLiteral("Refresh &Selected Feed"), this, [this] {
    const qint64 id = currentFeedId();
    if (id > 0)
      m_fetcher->refreshFeed(id);
    else
      refreshAll();
  });
  feed->addSeparator();
  feed->addAction(QStringLiteral("Re&name Feed…"), this, [this] {
    const qint64 id = currentFeedId();
    Feed f;
    if (id <= 0 || !m_store->feed(id, &f))
      return;
    bool ok = false;
    const QString title = QInputDialog::getText(this, QStringLiteral("Rename Feed"), QStringLiteral("Title:"),
                                                QLineEdit::Normal, displayTitle(f), &ok);
    if (ok) {
      m_store->renameFeed(id, title);
      reloadFeeds();
    }
  });
  feed->addAction(QStringLiteral("Refresh &Interval…"), this, [this] {
    const qint64 id = currentFeedId();
    Feed f;
    if (id <= 0 || !m_store->feed(id, &f))
      return;
    bool ok = false;
    const int minutes = QInputDialog::getInt(this, QStringLiteral("Refresh Interval"),
                                             QStringLiteral("Minutes between refreshes (15 or more):"), f.intervalMin,
                                             15, 24 * 60, 15, &ok);
    if (ok)
      m_store->setFeedInterval(id, minutes);
  });
  auto *remove = feed->addAction(QStringLiteral("&Remove Feed"), this, &MainWindow::removeSelectedFeed);
  remove->setObjectName(QStringLiteral("removeFeed"));

  auto *item = menuBar()->addMenu(QStringLiteral("&Item"));
  auto *next = item->addAction(QStringLiteral("&Next Unread"), this, &MainWindow::nextUnread);
  next->setShortcut(QKeySequence(QStringLiteral("N")));
  item->addAction(QStringLiteral("Mark as &Read / Unread"), this, [this] {
    Item it;
    if (m_currentItem > 0 && m_store->item(m_currentItem, &it)) {
      m_store->setRead(it.id, !it.read);
      reloadAll();
    }
  })->setShortcut(QKeySequence(QStringLiteral("M")));
  m_favorite = item->addAction(QStringLiteral("&Favorite"));
  m_favorite->setCheckable(true);
  m_favorite->setShortcut(QKeySequence(Qt::Key_S));
  m_favorite->setObjectName(QStringLiteral("favorite"));
  connect(m_favorite, &QAction::triggered, this, [this] { toggleFavorite(m_currentItem); });
  auto *all = item->addAction(QStringLiteral("Mark All as Read"), this, &MainWindow::markAllRead);
  all->setObjectName(QStringLiteral("markAllRead"));
  auto *open = item->addAction(QStringLiteral("&Open in Browser"), this, &MainWindow::openCurrentInBrowser);
  open->setShortcut(QKeySequence(QStringLiteral("Ctrl+B")));
  open->setObjectName(QStringLiteral("openInBrowser"));

  auto *view = menuBar()->addMenu(QStringLiteral("&View"));
  m_unreadOnly = view->addAction(QStringLiteral("&Unread Only"));
  m_unreadOnly->setCheckable(true);
  m_unreadOnly->setShortcut(QKeySequence(QStringLiteral("Ctrl+U")));
  m_unreadOnly->setObjectName(QStringLiteral("unreadOnly"));
  connect(m_unreadOnly, &QAction::toggled, this, [this] { reloadItems(); });
  auto *hidden = view->addAction(QStringLiteral("&Hidden by Rules…"), this, &MainWindow::showHiddenDialog);
  hidden->setObjectName(QStringLiteral("hiddenByRules"));
  auto *rules = view->addAction(QStringLiteral("&Mute and Block Rules…"), this, &MainWindow::showRulesDialog);
  rules->setObjectName(QStringLiteral("rules"));

  auto *help = menuBar()->addMenu(QStringLiteral("&Help"));
  auto *check = help->addAction(QStringLiteral("Check for &Updates…"), m_updater, &Updater::checkNow);
  check->setObjectName(QStringLiteral("checkForUpdates"));
  auto *startup = help->addAction(QStringLiteral("Check for Updates at Startup"));
  startup->setCheckable(true);
  startup->setChecked(Updater::checkAtStartupEnabled());
  startup->setObjectName(QStringLiteral("checkAtStartup"));
  connect(startup, &QAction::toggled, this, [](bool on) { Updater::setCheckAtStartupEnabled(on); });
  help->addSeparator();
  help->addAction(QStringLiteral("&About zfeed"), this, [this] {
    QMessageBox::about(this, QStringLiteral("About zfeed"),
                       QStringLiteral("<h3>zfeed %1</h3><p>A local RSS and Atom reader.</p>"
                                      "<p>MIT License. Copyright (c) 2026 Stephen B. Johnson.</p>"
                                      "<p><a href=\"https://github.com/sbj-ee/zfeed\">github.com/sbj-ee/zfeed</a></p>")
                           .arg(QLatin1String(kVersionString)));
  });
}

void MainWindow::updateTitle() {
  setWindowTitle(QStringLiteral("zfeed %1").arg(QLatin1String(kVersionString)));
}

qint64 MainWindow::currentFeedId() const {
  auto *it = m_feeds->currentItem();
  if (!it || !it->isSelected())
    return 0;
  return it->data(0, KindRole).toString() == QLatin1String("feed") ? it->data(0, IdRole).toLongLong() : 0;
}

QString MainWindow::currentFolder() const {
  auto *it = m_feeds->currentItem();
  if (!it || !it->isSelected())
    return {};
  return it->data(0, KindRole).toString() == QLatin1String("folder") ? it->data(0, FolderRole).toString() : QString();
}

void MainWindow::reloadAll() {
  reloadFeeds();
  reloadItems();
  updateStatus();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
  if (m_emptyHint && watched == m_items->viewport() && event->type() == QEvent::Resize)
    m_emptyHint->setGeometry(m_items->viewport()->rect());
  return QMainWindow::eventFilter(watched, event);
}

void MainWindow::updateEmptyHint() {
  const bool empty = m_store->feeds().isEmpty();
  m_emptyHint->setGeometry(m_items->viewport()->rect());
  m_emptyHint->setVisible(empty);
  if (empty)
    m_emptyHint->raise();
}

void MainWindow::reloadFeeds() {
  const qint64 selectedFeed = currentFeedId();
  const QString selectedFolder = currentFolder();
  const bool hadSelection = m_feeds->currentItem() && m_feeds->currentItem()->isSelected();
  QString selectedKind = hadSelection ? m_feeds->currentItem()->data(0, KindRole).toString() : QString();
  m_loading = true;
  m_feeds->clear();
  auto *all = new QTreeWidgetItem(m_feeds);
  const int unreadAll = m_store->unreadCount();
  all->setText(0, unreadAll > 0 ? QStringLiteral("All Items (%1)").arg(unreadAll) : QStringLiteral("All Items"));
  all->setData(0, LabelRole, QStringLiteral("All Items"));
  all->setData(0, UnreadCountRole, unreadAll);
  all->setData(0, KindRole, QStringLiteral("all"));

  auto *favorites = new QTreeWidgetItem(m_feeds);
  const int favoriteCount = m_store->favoriteCount();
  favorites->setText(0, QStringLiteral("Favorites (%1)").arg(favoriteCount));
  favorites->setData(0, LabelRole, QStringLiteral("Favorites (%1)").arg(favoriteCount));
  favorites->setData(0, KindRole, QStringLiteral("favorites"));

  QHash<QString, QTreeWidgetItem *> folders;
  QTreeWidgetItem *restore = selectedKind == QLatin1String("all") || selectedKind.isEmpty() ? all : nullptr;
  if (selectedKind == QLatin1String("favorites"))
    restore = favorites;
  for (const Feed &f : m_store->feeds()) {
    QTreeWidgetItem *parent = nullptr;
    if (!f.folder.isEmpty()) {
      parent = folders.value(f.folder);
      if (!parent) {
        parent = new QTreeWidgetItem(m_feeds);
        const int u = m_store->unreadCount(0, f.folder);
        parent->setText(0, u > 0 ? QStringLiteral("%1 (%2)").arg(f.folder).arg(u) : f.folder);
        parent->setData(0, LabelRole, f.folder);
        parent->setData(0, UnreadCountRole, u);
        parent->setData(0, KindRole, QStringLiteral("folder"));
        parent->setData(0, FolderRole, f.folder);
        parent->setExpanded(true);
        folders.insert(f.folder, parent);
        if (selectedKind == QLatin1String("folder") && selectedFolder == f.folder)
          restore = parent;
      }
    }
    auto *node = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_feeds);
    const int u = m_store->unreadCount(f.id);
    QString text = displayTitle(f);
    if (u > 0)
      text += QStringLiteral(" (%1)").arg(u);
    if (!f.lastError.isEmpty())
      text += QStringLiteral("  ⚠");
    node->setText(0, text);
    node->setData(0, LabelRole, displayTitle(f));
    node->setData(0, UnreadCountRole, u);
    node->setData(0, SuffixRole, f.lastError.isEmpty() ? QString() : QStringLiteral("  ⚠"));
    node->setToolTip(0, f.lastError.isEmpty() ? f.url : f.url + QStringLiteral("\n") + f.lastError);
    node->setData(0, IdRole, f.id);
    node->setData(0, KindRole, QStringLiteral("feed"));
    if (selectedKind == QLatin1String("feed") && selectedFeed == f.id)
      restore = node;
  }
  if (restore) {
    m_feeds->setCurrentItem(restore);
    restore->setSelected(true);
  }
  m_loading = false;
  updateEmptyHint();
}

void MainWindow::reloadItems() {
  const qint64 keep = m_currentItem;
  m_loading = true;
  m_items->clear();
  const bool favoritesOnly = currentKind() == QLatin1String("favorites");
  const bool unreadOnly = m_unreadOnly && m_unreadOnly->isChecked();
  const ItemFilter filter = favoritesOnly ? ItemFilter::Favorites
                                          : (unreadOnly ? ItemFilter::Unread : ItemFilter::All);
  QList<Item> list = m_store->items(filter, currentFeedId(), currentFolder());
  if (favoritesOnly && unreadOnly)
    list.removeIf([](const Item &it) { return it.read; });
  QListWidgetItem *restore = nullptr;
  for (const Item &it : list) {
    auto *row = new QListWidgetItem(m_items);
    QString text = it.title.isEmpty() ? QStringLiteral("(no title)") : plainText(it.title);
    text += QStringLiteral("\n") + it.feedTitle;
    const QString t = when(it.publishedAt);
    if (!t.isEmpty())
      text += QStringLiteral(" · ") + t;
    row->setText(text);
    row->setData(IdRole, it.id);
    row->setData(ReadRole, it.read);
    row->setData(StarredRole, it.starred);
    row->setData(TitleRole, it.title.isEmpty() ? QStringLiteral("(no title)") : plainText(it.title));
    row->setData(FeedNameRole, it.feedTitle);
    row->setData(DateTextRole, t);
    row->setToolTip(text);
    QFont font = row->font();
    font.setBold(!it.read);
    row->setFont(font);
    if (it.id == keep)
      restore = row;
  }
  if (restore) {
    m_items->setCurrentItem(restore);
  }
  m_loading = false;
  if (!restore && m_currentItem != 0) {
    // keep reader if the item is still shown; otherwise leave it
  }
}

void MainWindow::onFeedSelection() {
  if (m_loading)
    return;
  reloadItems();
  updateStatus();
}

void MainWindow::onItemSelection() {
  if (m_loading)
    return;
  auto *row = m_items->currentItem();
  if (!row)
    return;
  showItem(row->data(IdRole).toLongLong());
}

void MainWindow::selectItem(qint64 itemId) {
  for (int i = 0; i < m_items->count(); ++i) {
    if (m_items->item(i)->data(IdRole).toLongLong() == itemId) {
      m_items->setCurrentItem(m_items->item(i));
      showItem(itemId);
      return;
    }
  }
}

void MainWindow::showItem(qint64 id) {
  Item it;
  if (!m_store->item(id, &it))
    return;
  m_currentItem = id;
  if (!it.read) {
    m_store->setRead(id, true);
    if (auto *row = m_items->currentItem()) {
      QFont font = row->font();
      font.setBold(false);
      row->setFont(font);
      row->setData(ReadRole, true);
    }
    reloadFeeds();
  }
  QString body = it.content.isEmpty() ? it.summary : it.content;
  if (body.trimmed().isEmpty())
    body = QStringLiteral("<p><i>This item has no content. Open it in the browser to read it.</i></p>");
  QString header = article::renderHeader(plainText(it.title), it.feedTitle, it.author, when(it.publishedAt), it.link,
                                         m_reader->palette(), it.starred);
  updateFavoriteAction();
  if (it.hidden)
    header += QStringLiteral("<p><b>Hidden by rule:</b> %1</p>").arg(it.hiddenBy.toHtmlEscaped());
  QUrl base(it.link);
  m_reader->showArticle(header, body, base);
  updateStatus();
}

void MainWindow::updateStatus() {
  const int unread = m_store->unreadCount(currentFeedId(), currentFolder());
  m_statusLabel->setText(QStringLiteral("%1 unread").arg(unread));
  const int hidden = m_store->hiddenCount();
  m_hiddenLabel->setText(QStringLiteral("<a href=\"hidden\">%1 hidden by rules</a>").arg(hidden));
}

int MainWindow::hiddenCount() const { return m_store->hiddenCount(); }

QString MainWindow::hiddenCounterText() const { return m_hiddenLabel->text(); }

void MainWindow::addFeedDialog() {
  bool ok = false;
  const QString url = QInputDialog::getText(this, QStringLiteral("Add Feed"), QStringLiteral("Feed address:"),
                                            QLineEdit::Normal, QString(), &ok);
  if (!ok || url.trimmed().isEmpty())
    return;
  QString error;
  if (!addFeedUrl(url, &error))
    QMessageBox::warning(this, QStringLiteral("Add Feed"), error);
}

bool MainWindow::addFeedUrl(const QString &url, QString *error) {
  QString localError;
  const qint64 id = m_store->addFeed(url, QString(), QString(), &localError);
  if (id == 0 || !localError.isEmpty()) {
    if (error)
      *error = localError;
    return false;
  }
  reloadFeeds();
  m_fetcher->refreshFeed(id);
  return true;
}

void MainWindow::importOpmlDialog() {
  const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import OPML"), QString(),
                                                    QStringLiteral("OPML files (*.opml *.xml);;All files (*)"));
  if (path.isEmpty())
    return;
  QString error;
  const int n = importOpmlFile(path, &error);
  if (n < 0)
    QMessageBox::warning(this, QStringLiteral("Import OPML"), error);
  else
    QMessageBox::information(this, QStringLiteral("Import OPML"), QStringLiteral("Added %1 feed(s).").arg(n));
}

int MainWindow::importOpmlFile(const QString &path, QString *error) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    if (error)
      *error = QStringLiteral("Couldn't read %1.").arg(path);
    return -1;
  }
  QList<OpmlFeed> feeds;
  if (!parseOpml(f.readAll(), &feeds, error))
    return -1;
  int added = 0;
  for (const OpmlFeed &o : feeds) {
    if (normalizeFeedUrl(o.url).isEmpty())
      continue;
    if (m_store->feedIdForUrl(o.url))
      continue;
    if (m_store->addFeed(o.url, o.title, o.folder) > 0)
      ++added;
  }
  reloadAll();
  m_fetcher->refreshAll(true);
  return added;
}

void MainWindow::refreshAll() { m_fetcher->refreshAll(true); }

void MainWindow::removeSelectedFeed() {
  const qint64 id = currentFeedId();
  Feed f;
  if (id <= 0 || !m_store->feed(id, &f))
    return;
  if (QMessageBox::question(this, QStringLiteral("Remove Feed"),
                            QStringLiteral("Remove %1? Its favorites are kept under Favorites.").arg(displayTitle(f))) != QMessageBox::Yes)
    return;
  m_store->removeFeed(id);
  m_currentItem = 0;
  m_reader->clear();
  reloadAll();
}

QString MainWindow::currentKind() const {
  auto *it = m_feeds->currentItem();
  return it ? it->data(0, KindRole).toString() : QString();
}

void MainWindow::updateFavoriteAction() {
  if (!m_favorite)
    return;
  Item it;
  const bool have = m_currentItem > 0 && m_store->item(m_currentItem, &it);
  m_favorite->setEnabled(have);
  m_favorite->setChecked(have && it.starred);
}

void MainWindow::toggleFavorite(qint64 itemId) {
  Item it;
  if (itemId <= 0 || !m_store->item(itemId, &it))
    return;
  m_store->setStarred(itemId, !it.starred);
  reloadFeeds();
  reloadItems();
  if (m_currentItem == itemId) {
    Item updated;
    if (m_store->item(itemId, &updated))
      showItem(itemId);
    else {
      m_currentItem = 0;
      m_reader->clear();
    }
  }
  updateFavoriteAction();
}

void MainWindow::markAllRead() {
  m_store->markAllRead(currentFeedId(), currentFolder());
  reloadAll();
}

void MainWindow::toggleUnreadOnly() { m_unreadOnly->toggle(); }

void MainWindow::nextUnread() {
  const int start = m_items->currentRow();
  for (int step = 1; step <= m_items->count(); ++step) {
    const int row = (start + step) % qMax(1, m_items->count());
    Item it;
    if (m_store->item(m_items->item(row)->data(IdRole).toLongLong(), &it) && !it.read) {
      m_items->setCurrentRow(row);
      return;
    }
  }
}

void MainWindow::openCurrentInBrowser() {
  Item it;
  if (m_currentItem > 0 && m_store->item(m_currentItem, &it))
    openLink(QUrl(it.link));
}

void MainWindow::openLink(const QUrl &url) {
  if (url.scheme().compare(QLatin1String("zfeed"), Qt::CaseInsensitive) == 0) {
    if (url.toString().contains(QLatin1String("favorite")))
      toggleFavorite(m_currentItem);
    return;
  }
  const QString scheme = url.scheme().toLower();
  if (scheme != QLatin1String("http") && scheme != QLatin1String("https") && scheme != QLatin1String("mailto")) {
    statusBar()->showMessage(QStringLiteral("Only http, https and mailto links can be opened."), 4000);
    return;
  }
  QDesktopServices::openUrl(url);
}

void MainWindow::showHiddenDialog() {
  QDialog dialog(this);
  dialog.setObjectName(QStringLiteral("hiddenDialog"));
  dialog.setWindowTitle(QStringLiteral("Hidden by Rules"));
  auto *layout = new QVBoxLayout(&dialog);
  auto *list = new QListWidget(&dialog);
  list->setObjectName(QStringLiteral("hiddenList"));
  layout->addWidget(new QLabel(QStringLiteral("Items hidden by mute and block rules. Hidden items are kept, so "
                                              "removing a rule brings them back."),
                               &dialog));
  layout->addWidget(list, 1);
  auto reload = [&] {
    list->clear();
    for (const Item &it : m_store->items(ItemFilter::Hidden)) {
      auto *row = new QListWidgetItem(list);
      row->setText(QStringLiteral("%1\n%2 · hidden by: %3").arg(plainText(it.title), it.feedTitle, it.hiddenBy));
      row->setData(IdRole, it.id);
    }
  };
  reload();
  auto *buttons = new QDialogButtonBox(&dialog);
  auto *show = buttons->addButton(QStringLiteral("&Show This Item"), QDialogButtonBox::ActionRole);
  show->setObjectName(QStringLiteral("showHiddenItem"));
  auto *rules = buttons->addButton(QStringLiteral("&Edit Rules…"), QDialogButtonBox::ActionRole);
  buttons->addButton(QDialogButtonBox::Close);
  layout->addWidget(buttons);
  connect(show, &QPushButton::clicked, &dialog, [&] {
    if (auto *row = list->currentItem()) {
      m_store->setForceShown(row->data(IdRole).toLongLong(), true);
      reload();
      reloadAll();
    }
  });
  connect(rules, &QPushButton::clicked, &dialog, [&] {
    showRulesDialog();
    reload();
  });
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
  dialog.resize(640, 420);
  dialog.exec();
  reloadAll();
}

void MainWindow::showRulesDialog() {
  QDialog dialog(this);
  dialog.setObjectName(QStringLiteral("rulesDialog"));
  dialog.setWindowTitle(QStringLiteral("Mute and Block Rules"));
  auto *layout = new QVBoxLayout(&dialog);
  layout->addWidget(new QLabel(QStringLiteral("Keywords and phrases match whole words in the title, summary or author. "
                                              "Domains match the item's link and the feed's own site."),
                               &dialog));
  auto *list = new QListWidget(&dialog);
  list->setObjectName(QStringLiteral("rulesList"));
  layout->addWidget(list, 1);
  auto reload = [&] {
    list->clear();
    for (const Rule &r : m_store->rules()) {
      auto *row = new QListWidgetItem(list);
      QString kind = r.kind == QLatin1String("domain") ? QStringLiteral("domain") : QStringLiteral("mute");
      row->setText(QStringLiteral("%1: %2%3").arg(kind, r.pattern, r.enabled ? QString() : QStringLiteral(" (off)")));
      row->setData(IdRole, r.id);
    }
  };
  reload();
  auto *form = new QHBoxLayout();
  auto *edit = new QLineEdit(&dialog);
  edit->setObjectName(QStringLiteral("rulePattern"));
  edit->setPlaceholderText(QStringLiteral("Word or phrase"));
  auto *addMute = new QPushButton(QStringLiteral("Add &Mute"), &dialog);
  addMute->setObjectName(QStringLiteral("addMute"));
  auto *domainEdit = new QLineEdit(&dialog);
  domainEdit->setObjectName(QStringLiteral("domainPattern"));
  domainEdit->setPlaceholderText(QStringLiteral("Domain, e.g. news.example.com"));
  auto *addDomain = new QPushButton(QStringLiteral("Add &Domain"), &dialog);
  addDomain->setObjectName(QStringLiteral("addDomain"));
  form->addWidget(edit, 1);
  form->addWidget(addMute);
  form->addWidget(domainEdit, 1);
  form->addWidget(addDomain);
  layout->addLayout(form);
  auto *buttons = new QDialogButtonBox(&dialog);
  auto *toggle = buttons->addButton(QStringLiteral("&Enable / Disable"), QDialogButtonBox::ActionRole);
  auto *remove = buttons->addButton(QStringLiteral("&Remove"), QDialogButtonBox::ActionRole);
  auto *preset = buttons->addButton(QStringLiteral("Add News &Preset"), QDialogButtonBox::ActionRole);
  buttons->addButton(QDialogButtonBox::Close);
  layout->addWidget(buttons);

  auto addMuteRule = [&] {
    QString error;
    if (!edit->text().trimmed().isEmpty()) {
      m_store->addRule(QStringLiteral("keyword"), edit->text(), false, &error);
      edit->clear();
      reload();
      reloadAll();
    }
  };
  connect(addMute, &QPushButton::clicked, &dialog, addMuteRule);
  connect(edit, &QLineEdit::returnPressed, &dialog, addMuteRule);
  connect(addDomain, &QPushButton::clicked, &dialog, [&] {
    QString error;
    if (m_store->addRule(QStringLiteral("domain"), domainEdit->text(), false, &error) == 0 && !error.isEmpty())
      QMessageBox::warning(&dialog, QStringLiteral("Add Domain"), error);
    domainEdit->clear();
    reload();
    reloadAll();
  });
  connect(remove, &QPushButton::clicked, &dialog, [&] {
    if (auto *row = list->currentItem()) {
      m_store->removeRule(row->data(IdRole).toLongLong());
      reload();
      reloadAll();
    }
  });
  connect(toggle, &QPushButton::clicked, &dialog, [&] {
    if (auto *row = list->currentItem()) {
      const qint64 id = row->data(IdRole).toLongLong();
      for (const Rule &r : m_store->rules()) {
        if (r.id == id)
          m_store->setRuleEnabled(id, !r.enabled);
      }
      reload();
      reloadAll();
    }
  });
  connect(preset, &QPushButton::clicked, &dialog, [&] {
    for (const QString &d : newsPresetDomains())
      m_store->addRule(QStringLiteral("domain"), d, true);
    m_store->setSetting(QStringLiteral("news_preset"), QStringLiteral("on"));
    reload();
    reloadAll();
  });
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
  dialog.resize(720, 460);
  dialog.exec();
  reloadAll();
}

void MainWindow::showFirstRunPromptIfNeeded() {
  if (!m_store->setting(QStringLiteral("news_preset")).isEmpty())
    return;
  QMessageBox box(this);
  box.setObjectName(QStringLiteral("firstRunPrompt"));
  box.setWindowTitle(QStringLiteral("News Domain Blocklist"));
  box.setIcon(QMessageBox::Question);
  box.setText(QStringLiteral("Add the mainstream news domain blocklist?"));
  box.setInformativeText(QStringLiteral(
      "If you add it, zfeed starts hiding items from mainstream news sites now, including links to them from "
      "aggregators such as Hacker News. The preset is off unless you add it, and you can change it later in "
      "View > Mute and Block Rules."));
  auto *yes = box.addButton(QStringLiteral("Add Preset"), QMessageBox::AcceptRole);
  auto *no = box.addButton(QStringLiteral("Not Now"), QMessageBox::RejectRole);
  box.setDefaultButton(no);
  box.exec();
  if (box.clickedButton() == yes) {
    for (const QString &d : newsPresetDomains())
      m_store->addRule(QStringLiteral("domain"), d, true);
    m_store->setSetting(QStringLiteral("news_preset"), QStringLiteral("on"));
  } else {
    m_store->setSetting(QStringLiteral("news_preset"), QStringLiteral("off"));
  }
  Q_UNUSED(yes);
  reloadAll();
}

} // namespace zfeed
