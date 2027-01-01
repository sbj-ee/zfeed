#include "ReadStateDelegate.hpp"

#include <QApplication>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace zfeed {

namespace {
bool isDark(const QPalette &p) { return p.color(QPalette::Base).lightness() < 128; }

QColor mix(const QColor &a, const QColor &b, double partA) {
  return QColor::fromRgbF(a.redF() * partA + b.redF() * (1 - partA), a.greenF() * partA + b.greenF() * (1 - partA),
                          a.blueF() * partA + b.blueF() * (1 - partA));
}

double luminance(const QColor &c) {
  const auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
  return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

double contrast(const QColor &a, const QColor &b) {
  const double la = luminance(a);
  const double lb = luminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// Text color for a selected row: the palette's highlighted text when it is
// readable on the highlight, otherwise black or white, whichever contrasts more.
QColor selectedTextColor(const QPalette &p) {
  const QColor bg = p.color(QPalette::Highlight);
  const QColor fg = p.color(QPalette::HighlightedText);
  if (contrast(fg, bg) >= 4.5)
    return fg;
  return contrast(Qt::black, bg) >= contrast(Qt::white, bg) ? QColor(Qt::black) : QColor(Qt::white);
}
} // namespace

QColor accentColor(const QPalette &palette) { return palette.color(QPalette::Highlight); }

QColor dimColor(const QPalette &palette) {
  return mix(palette.color(QPalette::Text), palette.color(QPalette::Base), isDark(palette) ? 0.55 : 0.6);
}

QColor brightTextColor(const QPalette &palette) {
  return isDark(palette) ? QColor(Qt::white) : palette.color(QPalette::Text);
}

void ItemListDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const {
  QStyledItemDelegate::initStyleOption(option, index);
  const QVariant read = index.data(ReadRole);
  if (!read.isValid())
    return;
  const bool selected = option->state & QStyle::State_Selected;
  if (selected) {
    const QColor fg = selectedTextColor(option->palette);
    option->palette.setColor(QPalette::Text, fg);
    option->palette.setColor(QPalette::HighlightedText, fg);
  } else {
    option->palette.setColor(QPalette::Text, read.toBool() ? dimColor(option->palette) : brightTextColor(option->palette));
  }
  option->font.setBold(!read.toBool());
}

QSize ItemListDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const {
  QSize s = QStyledItemDelegate::sizeHint(option, index);
  s.rwidth() += 14; // room for the unread dot
  return s;
}

void ItemListDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
  QStyleOptionViewItem opt(option);
  initStyleOption(&opt, index);
  const QRect full = opt.rect;
  const int dotArea = 14;
  opt.rect = full.adjusted(dotArea, 0, 0, 0);
  const QWidget *w = opt.widget;
  QStyle *style = w ? w->style() : QApplication::style();
  // Paint the background across the whole row, including the dot area.
  QStyleOptionViewItem bg(opt);
  bg.rect = full;
  bg.text.clear();
  bg.icon = QIcon();
  style->drawControl(QStyle::CE_ItemViewItem, &bg, painter, w);
  style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, w);

  const QVariant read = index.data(ReadRole);
  if (read.isValid() && !read.toBool()) {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(accentColor(option.palette));
    const int d = 7;
    const QFontMetrics fm(opt.font);
    // Center the dot on the first text line.
    const int y = full.top() + 4 + fm.ascent() / 2;
    painter->drawEllipse(QPoint(full.left() + dotArea / 2, y), d / 2 + 1, d / 2 + 1);
    painter->restore();
  }
}

void FeedTreeDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
  QStyleOptionViewItem opt(option);
  initStyleOption(&opt, index);
  const int unread = index.data(UnreadCountRole).toInt();
  const bool selected = opt.state & QStyle::State_Selected;
  const QString label = index.data(LabelRole).toString();
  const QString suffix = index.data(SuffixRole).toString();
  const QWidget *w = opt.widget;
  QStyle *style = w ? w->style() : QApplication::style();

  QStyleOptionViewItem bg(opt);
  bg.text.clear();
  style->drawControl(QStyle::CE_ItemViewItem, &bg, painter, w);

  QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, w);
  QColor base;
  if (selected)
    base = selectedTextColor(opt.palette);
  else if (unread > 0)
    base = opt.palette.color(QPalette::Text);
  else
    base = dimColor(opt.palette);
  QColor accent = accentColor(opt.palette);
  if (selected && contrast(accent, opt.palette.color(QPalette::Highlight)) < 2.0)
    accent = base; // the accent is the selection color itself; keep the count readable

  painter->save();
  painter->setClipRect(textRect);
  painter->setFont(opt.font);
  const QFontMetrics fm(opt.font);
  int x = textRect.left();
  const int y = textRect.top() + (textRect.height() - fm.height()) / 2 + fm.ascent();
  painter->setPen(base);
  painter->drawText(x, y, label);
  x += fm.horizontalAdvance(label);
  if (unread > 0) {
    const QString count = QStringLiteral(" (%1)").arg(unread);
    painter->setPen(accent);
    painter->drawText(x, y, count);
    x += fm.horizontalAdvance(count);
  }
  if (!suffix.isEmpty()) {
    painter->setPen(base);
    painter->drawText(x, y, suffix);
  }
  painter->restore();
}

} // namespace zfeed
