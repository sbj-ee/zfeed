#include "MainWindow.hpp"

#include "LinuxUpdate.hpp"
#include "Store.hpp"
#include "Theme.hpp"
#include "Updater.hpp"
#include "version.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QMessageBox>
#include <QProcess>
#include <QTextStream>

using namespace zfeed;

int main(int argc, char *argv[]) {
  QApplication app(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("zfeed"));
  QCoreApplication::setApplicationVersion(QLatin1String(kVersionString));
  QCoreApplication::setOrganizationName(QStringLiteral("sbj-ee"));
  QGuiApplication::setDesktopFileName(QStringLiteral("zfeed"));

  QIcon icon;
  icon.addFile(QStringLiteral(":/zfeed/icons/zfeed-icon-32.png"), QSize(32, 32));
  icon.addFile(QStringLiteral(":/zfeed/icons/zfeed-icon-128.png"), QSize(128, 128));
  icon.addFile(QStringLiteral(":/zfeed/icons/zfeed-icon-256.png"), QSize(256, 256));
  icon.addFile(QStringLiteral(":/zfeed/icons/zfeed-icon-512.png"), QSize(512, 512));
  QApplication::setWindowIcon(icon);
  theme::apply(app);

  QCommandLineParser parser;
  parser.setApplicationDescription(QStringLiteral("zfeed: a local RSS and Atom reader"));
  parser.addHelpOption();
  parser.addVersionOption();
  QCommandLineOption dbOption(QStringLiteral("database"), QStringLiteral("Database file."), QStringLiteral("path"));
  parser.addOption(dbOption);
  QCommandLineOption importOpmlOption(QStringLiteral("import-opml"),
                                     QStringLiteral("Import the feeds in an OPML file, then open the window."),
                                     QStringLiteral("file"));
  parser.addOption(importOpmlOption);
  parser.process(app);

  Store store;
  const QString path = parser.isSet(dbOption) ? parser.value(dbOption) : Store::defaultPath();
  QString error;
  if (!store.open(path, &error)) {
    QMessageBox::critical(nullptr, QStringLiteral("zfeed"), QStringLiteral("Could not open the zfeed database:\n%1").arg(error));
    return 1;
  }

  MainWindow window(&store);
  if (parser.isSet(importOpmlOption)) {
    QTextStream err(stderr);
    const QString file = parser.value(importOpmlOption);
    QString importError;
    const int added = window.importOpmlFile(file, &importError);
    if (added < 0)
      err << "zfeed: OPML import failed: " << importError << Qt::endl;
    else
      err << "zfeed: imported " << file << ": added " << added << " feed(s)." << Qt::endl;
  }
  window.show();
  window.showFirstRunPromptIfNeeded();
  const int result = app.exec();
  store.close();

  if (Updater::restartPending()) {
    const QString binary = QStringLiteral("/usr/bin/zfeed");
    if (QFileInfo::exists(binary))
      QProcess::startDetached(binary, {}, QDir::homePath());
  }
  return result;
}
