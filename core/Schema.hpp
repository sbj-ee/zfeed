#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace zfeed {

// One forward-only schema step. Versions start at 1 and are contiguous.
struct Migration {
  int version = 0;
  QStringList statements;
};

// Later schema changes are appended here; never edit a released migration.
const QList<Migration> &migrations();
int latestSchemaVersion();
int currentSchemaVersion(QSqlDatabase db);

// Applies every migration newer than the recorded version, each in its own
// transaction. Refuses a database newer than this build.
bool migrateSchema(QSqlDatabase db, const QList<Migration> &steps, QString *error = nullptr);

} // namespace zfeed
