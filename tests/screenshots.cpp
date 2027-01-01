// Generates README screenshots from synthetic data. Run with QT_QPA_PLATFORM=offscreen.
#include "MainWindow.hpp"
#include "Rules.hpp"
#include "Synthetic.hpp"
#include "Theme.hpp"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QIcon>
#include <QListWidget>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>

using namespace zfeed;

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  if (argc != 2 || QGuiApplication::platformName() != QLatin1String("offscreen"))
    return 2;
  QCoreApplication::setApplicationName(QStringLiteral("zfeed"));
  QCoreApplication::setOrganizationName(QStringLiteral("sbj-ee"));
  qputenv("ZFEED_NO_STARTUP_NETWORK", "1");
  QApplication::setWindowIcon(QIcon(QStringLiteral(":/zfeed/icons/zfeed-icon-256.png")));
  theme::apply(app);
  const QDir out(QString::fromLocal8Bit(argv[1]));
  QDir().mkpath(out.path());

  QTemporaryDir dir;
  Store s;
  if (!s.open(dir.filePath("data/zfeed.db")))
    return 1;
  populateSynthetic(s);
  MainWindow w(&s);
  w.resize(1280, 760);
  w.show();
  app.processEvents();

  bool ok = true;
  auto capture = [&](const QString &name) {
    return [&, name] {
      QWidget *d = QApplication::activeModalWidget();
      if (!d) {
        ok = false;
        return;
      }
      app.processEvents();
      ok = d->grab().save(out.filePath(name)) && ok;
      d->close();
      if (auto *dialog = qobject_cast<QDialog *>(d))
        dialog->reject();
    };
  };
  QTimer::singleShot(100, &w, capture("first-run.png"));
  w.showFirstRunPromptIfNeeded();

  for (const QString &d : newsPresetDomains())
    s.addRule("domain", d, true);
  s.setSetting("news_preset", "on");
  w.reloadAll();
  for (const Item &it : s.items(ItemFilter::All))
    if (it.title == "Debugging a BGP route leak")
      w.selectItem(it.id);
  for (int i = 0; i < 5; ++i)
    app.processEvents();
  ok = w.grab().save(out.filePath("reader.png")) && ok;

  QTimer::singleShot(100, &w, capture("hidden.png"));
  w.showHiddenDialog();
  QTimer::singleShot(100, &w, capture("rules.png"));
  w.showRulesDialog();
  return ok ? 0 : 1;
}
