#pragma once

#include <QStyledItemDelegate>

namespace zfeed {

// Data roles shared by the item list and the feed tree.
enum ReadStateRoles {
  ReadRole = Qt::UserRole + 20,   // item list: bool, true when the item is read
  UnreadCountRole,                // feed tree: int, unread items under this node
  LabelRole,                      // feed tree: QString, the name without the count
  SuffixRole,                     // feed tree: QString, e.g. the error marker
  StarredRole,                    // item list: bool, true when the item is a favorite
  TitleRole,                      // item list: QString, the item title
  FeedNameRole,                   // item list: QString, the feed name
  DateTextRole,                   // item list: QString, the formatted date (may be empty)
};

QColor accentColor(const QPalette &palette);
QColor dimColor(const QPalette &palette);
QColor brightTextColor(const QPalette &palette);
// Item list title of a read item: light gray, clearly readable, dimmer than
// the bold white of unread titles.
QColor readTitleColor(const QPalette &palette);
// Item list meta line (feed and date): muted, and distinct from the title.
QColor metaTextColor(const QPalette &palette);
// Feed tree label of a node with nothing unread: readable, slightly dimmed.
QColor quietFeedColor(const QPalette &palette);
// Star colors: gold when set, a subtle outline when not, adjusted on selected
// rows so the star keeps contrast against the selection color.
QColor starFillColor(const QPalette &palette, bool selected);
QColor starOutlineColor(const QPalette &palette, bool selected);

// The meta line "feed · date". When it does not fit in width, the feed name
// is elided in the middle and the date is always kept in full. With no date,
// the feed name alone is elided in the middle.
QString metaLineText(const QString &feedName, const QString &dateText, const QFontMetrics &metrics, int width);

// Item list: every row has the same two-line layout, a title line and a
// smaller italic meta line (feed · date), with even vertical padding and a
// subtle divider under each row. Unread rows are bright and bold with a small
// accent dot; read rows have a light gray title. Selected rows use a text
// color that contrasts with the selection highlight.
class ItemListDelegate : public QStyledItemDelegate {
  Q_OBJECT
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
  QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
  bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;

  // The clickable star area at the right edge of a row.
  static QRect starRect(const QRect &rowRect);
  static constexpr int kStarArea = 26;
  static constexpr int kDotArea = 14;

  // Fonts used for the two lines, derived from the view font.
  static QFont titleFont(const QFont &base, bool bold);
  static QFont metaFont(const QFont &base);
  // Fixed row height from font metrics, the same for every row.
  static int rowHeight(const QFont &base);

signals:
  void starClicked(qint64 itemId);

protected:
  void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;
};

// Feed tree: the unread count is drawn in the accent color, and nodes with
// no unread items are shown in a slightly dimmed but readable color.
class FeedTreeDelegate : public QStyledItemDelegate {
  Q_OBJECT
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

} // namespace zfeed
