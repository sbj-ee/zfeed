#include "Theme.hpp"

#include <QApplication>
#include <QPalette>
#include <QStyleFactory>
#include <QWidget>

namespace zfeed::theme {

int scaled(int pixels) { return pixels; }

void apply(QApplication &app) {
  if (QStyleFactory::keys().contains(QStringLiteral("Fusion")))
    app.setStyle(QStringLiteral("Fusion"));
}

void apply(QWidget *widget) { Q_UNUSED(widget); }

} // namespace zfeed::theme
