#include "Fetcher.hpp"

#include "FeedParser.hpp"

#include <QDateTime>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace zfeed {

Fetcher::Fetcher(Store *store, QObject *parent) : QObject(parent), m_store(store) {}

void Fetcher::refreshAll(bool manual) {
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  for (const Feed &f : m_store->feeds()) {
    if (manual || f.nextFetch <= now)
      enqueue(f.id);
  }
  pump();
  if (!isBusy())
    emit refreshFinished();
}

void Fetcher::refreshFeed(qint64 feedId) {
  enqueue(feedId);
  pump();
}

void Fetcher::enqueue(qint64 feedId) {
  if (m_queue.contains(feedId))
    return;
  for (const Job &j : m_active) {
    if (j.feedId == feedId)
      return;
  }
  m_queue << feedId;
}

void Fetcher::pump() {
  const bool wasBusy = isBusy();
  for (qsizetype i = 0; i < m_queue.size() && m_active.size() < kMaxConcurrent;) {
    Feed f;
    if (!m_store->feed(m_queue.at(i), &f)) {
      m_queue.removeAt(i);
      continue;
    }
    const QString host = hostOf(f.url);
    if (m_activeHosts.contains(host)) {
      ++i;
      continue;
    }
    const qint64 id = m_queue.takeAt(i);
    start(id);
  }
  if (wasBusy != isBusy())
    emit busyChanged(isBusy());
}

void Fetcher::start(qint64 feedId) {
  Feed f;
  if (!m_store->feed(feedId, &f))
    return;
  QNetworkRequest req{QUrl(f.url)};
  req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
  req.setRawHeader("Accept", "application/rss+xml, application/atom+xml, application/xml, text/xml;q=0.9, */*;q=0.8");
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  req.setMaximumRedirectsAllowed(5);
  req.setTransferTimeout(20000);
  if (!f.etag.isEmpty())
    req.setRawHeader("If-None-Match", f.etag.toUtf8());
  if (!f.lastModified.isEmpty())
    req.setRawHeader("If-Modified-Since", f.lastModified.toUtf8());
  QNetworkReply *reply = m_nam.get(req);
  Job job;
  job.feedId = feedId;
  job.host = hostOf(f.url);
  job.reply = reply;
  m_active.insert(reply, job);
  m_activeHosts.insert(job.host);
  connect(reply, &QNetworkReply::readyRead, this, [this, reply] { onReadyRead(reply); });
  connect(reply, &QNetworkReply::finished, this, [this, reply] { onFinished(reply); });
}

void Fetcher::onReadyRead(QNetworkReply *reply) {
  auto it = m_active.find(reply);
  if (it == m_active.end())
    return;
  it->body += reply->readAll();
  if (it->body.size() > kMaxBytes) {
    it->tooBig = true;
    reply->abort();
  }
}

void Fetcher::onFinished(QNetworkReply *reply) {
  finishJob(reply);
  reply->deleteLater();
  pump();
  if (!isBusy())
    emit refreshFinished();
}

void Fetcher::finishJob(QNetworkReply *reply) {
  auto it = m_active.find(reply);
  if (it == m_active.end())
    return;
  Job job = it.value();
  m_active.erase(it);
  m_activeHosts.remove(job.host);
  job.body += reply->readAll();
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  Feed feed;
  m_store->feed(job.feedId, &feed);

  auto fail = [&](const QString &why, int retryAfter = 0) {
    m_store->recordFetchFailure(job.feedId, why, now, retryAfter);
    emit feedFailed(job.feedId, why);
  };

  if (job.tooBig || job.body.size() > kMaxBytes) {
    fail(QStringLiteral("The feed is larger than 5 MB."));
    return;
  }
  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (status == 304) {
    m_store->recordFetchSuccess(job.feedId, feed.etag, feed.lastModified, now);
    emit feedUpdated(job.feedId, 0, 0);
    return;
  }
  if (reply->error() != QNetworkReply::NoError || status >= 400 || status == 0) {
    int retryAfter = 0;
    const QByteArray ra = reply->rawHeader("Retry-After").trimmed();
    if (!ra.isEmpty()) {
      bool ok = false;
      const int secs = ra.toInt(&ok);
      if (ok)
        retryAfter = secs;
      else {
        const qint64 when = parseFeedDate(QString::fromLatin1(ra));
        if (when > now)
          retryAfter = static_cast<int>(when - now);
      }
    }
    QString why = status >= 400 ? QStringLiteral("HTTP %1").arg(status) : reply->errorString();
    fail(why, retryAfter);
    return;
  }
  const QUrl finalUrl = reply->url();
  if (finalUrl.scheme() != QLatin1String("http") && finalUrl.scheme() != QLatin1String("https")) {
    fail(QStringLiteral("The feed redirected to an unsupported address."));
    return;
  }

  ParsedFeed parsed;
  QString error;
  if (!parseFeed(job.body, &parsed, &error)) {
    fail(error);
    return;
  }
  // Resolve relative item links against the feed address.
  const QUrl base = parsed.siteUrl.isEmpty() ? finalUrl : finalUrl.resolved(QUrl(parsed.siteUrl));
  for (ParsedItem &item : parsed.items) {
    if (!item.link.isEmpty()) {
      const QUrl link(item.link);
      if (link.isRelative())
        item.link = base.resolved(link).toString();
    }
  }
  m_store->updateFeedMeta(job.feedId, parsed.title, parsed.siteUrl);
  int hidden = 0;
  const int added = m_store->storeItems(job.feedId, parsed.items, now, &hidden);
  const QString etag = QString::fromLatin1(reply->rawHeader("ETag"));
  const QString lm = QString::fromLatin1(reply->rawHeader("Last-Modified"));
  m_store->recordFetchSuccess(job.feedId, etag, lm, now);
  emit feedUpdated(job.feedId, added, hidden);
}

} // namespace zfeed
