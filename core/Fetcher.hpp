#pragma once

#include "Store.hpp"

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>

class QNetworkReply;

namespace zfeed {

// Fetches feeds with conditional GET, a size limit, limited concurrency and
// per-feed backoff. Runs inside the app; there is no background daemon.
class Fetcher : public QObject {
  Q_OBJECT
public:
  explicit Fetcher(Store *store, QObject *parent = nullptr);

  void setUserAgent(const QByteArray &ua) { m_userAgent = ua; }
  // Test hook: allow http://127.0.0.1 mock servers. Production accepts any http(s) feed.
  bool isBusy() const { return !m_active.isEmpty() || !m_queue.isEmpty(); }

  // Queue feeds whose next_fetch has passed. manual ignores the schedule.
  void refreshAll(bool manual);
  void refreshFeed(qint64 feedId);

  static constexpr qint64 kMaxBytes = 5 * 1024 * 1024;
  static constexpr int kMaxConcurrent = 4;

signals:
  void feedUpdated(qint64 feedId, int newItems, int hiddenNew);
  void feedFailed(qint64 feedId, const QString &error);
  void refreshFinished();
  void busyChanged(bool busy);

private:
  struct Job {
    qint64 feedId = 0;
    QString host;
    QNetworkReply *reply = nullptr;
    QByteArray body;
    bool tooBig = false;
  };

  void enqueue(qint64 feedId);
  void pump();
  void start(qint64 feedId);
  void onReadyRead(QNetworkReply *reply);
  void onFinished(QNetworkReply *reply);
  void finishJob(QNetworkReply *reply);

  Store *m_store = nullptr;
  QNetworkAccessManager m_nam;
  QList<qint64> m_queue;
  QHash<QNetworkReply *, Job> m_active;
  QSet<QString> m_activeHosts;
  QByteArray m_userAgent = "zfeed";
};

} // namespace zfeed
