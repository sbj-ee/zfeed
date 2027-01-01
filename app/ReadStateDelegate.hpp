#pragma once

#include <QStyledItemDelegate>

namespace zfeed {

// Data roles shared by the item list and the feed tree.
enum ReadStateRoles {
  ReadRole = Qt::UserRole + 20,   // item list: bool, true when the item is read
  UnreadCountRole,                // feed tree: int, unread items under this node
  LabelRole,                      // feed tree: QString, the name without the count
  SuffixRole,                     // feed tree: QString, e.g. the error marker
};

QColor accentColor(const QPalette &palette);
QColor dimColor(const QPalette &palette);
QColor brightTextColor(const QPalette &palette);

// Item list: unread rows are bright and bold with a small accent dot; read
// rows are dimmed gray. Selected rows use a text color that contrasts with
// the selection highlight.
class ItemListDelegate : public QStyledItemDelegate {
  Q_OBJECT
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
  QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

protected:
  void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;
};

// Feed tree: the unread count is drawn in the accent color, and nodes with
// no unread items are dimmed.
class FeedTreeDelegate : public QStyledItemDelegate {
  Q_OBJECT
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

} // namespace zfeed
