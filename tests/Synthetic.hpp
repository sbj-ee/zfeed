#pragma once

#include "Store.hpp"

#include <QDateTime>

// Synthetic data for UI tests and README screenshots.
inline void populateSynthetic(zfeed::Store &s) {
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  const qint64 net = s.addFeed("https://example.com/network.xml", "Network Engineering Notes", "Networking");
  const qint64 linux = s.addFeed("https://example.org/linux.xml", "Linux Kernel Diary", "Linux");
  const qint64 elec = s.addFeed("https://example.net/electronics.xml", "Electronics Workbench", "Electronics");
  const qint64 hn = s.addFeed("https://example.com/aggregate.xml", "Community Links", "");

  auto item = [now](const QString &id, const QString &title, const QString &body, int hours, const QString &link = {}) {
    zfeed::ParsedItem p;
    p.guid = id;
    p.title = title;
    p.content = "<p>" + body + "</p>";
    p.summary = p.content;
    p.author = "Alex Example";
    p.link = link.isEmpty() ? "https://example.com/posts/" + id : link;
    p.published = now - hours * 3600;
    return p;
  };
  s.storeItems(net,
               {item("1", "Debugging a BGP route leak",
                     "A step-by-step look at how an unexpected route appeared, and which filters stopped it "
                     "from spreading.</p><h3>What to check</h3><ul><li>Prefix filters on every peer</li>"
                     "<li>Maximum-prefix limits</li><li>Origin validation</li></ul><p>All examples in this note "
                     "use documentation networks.",
                     1),
                item("2", "Measuring latency with a home lab", "Simple measurements across a small routed network.", 5),
                item("3", "Sponsored giveaway for readers", "A promotional message.", 7)},
               now);
  s.storeItems(linux,
               {item("4", "New filesystem changes in this release", "An overview of storage improvements.", 2),
                item("5", "Tracing scheduler delays", "Using tracing tools to find where time is spent.", 8)},
               now);
  s.storeItems(elec,
               {item("6", "Building a low-noise bench supply", "Design notes for a linear power supply.", 3),
                item("7", "Political season: a news roundup", "Unrelated commentary.", 9)},
               now);
  s.storeItems(hn,
               {item("8", "A newspaper story about nothing technical", "Linked article.", 4,
                     "https://www.nytimes.com/example"),
                item("9", "An open-source logic analyzer", "Hardware design and firmware.", 6)},
               now);
  s.addRule("keyword", "giveaway");
  s.addRule("phrase", "political season");
  for (const auto &it : s.items(zfeed::ItemFilter::All)) {
    if (it.title == "Measuring latency with a home lab" || it.title == "Tracing scheduler delays")
      s.setRead(it.id, true);
  }
}
