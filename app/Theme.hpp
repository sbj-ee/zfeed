#pragma once

class QApplication;
class QWidget;

namespace zfeed::theme {

int scaled(int pixels);
void apply(QApplication &app);
void apply(QWidget *widget);

} // namespace zfeed::theme
