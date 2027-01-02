<p align="center"><img src="assets/icons/zfeed-icon-128.png" alt="zfeed" width="96"></p>

<h1 align="center">zfeed</h1>

**0.1.5**

zfeed is a local RSS and Atom reader for Linux. Subscriptions, articles, and read state stay on your computer in a SQLite database. There is no account, cloud service, or telemetry.

![The three-pane zfeed reader](docs/screenshots/reader.png)

## Features in v0.1

- Add RSS 2.0, RSS 1.0 (RDF), and Atom feeds by URL, or import OPML with its folders.
- Refresh manually or automatically. Feeds refresh every 60 minutes by default, and each feed can have its own interval (15 minutes minimum).
- Read articles in a three-pane window. The reader does not run JavaScript, load remote images, or open local files.
- Keep track of read and unread articles.
- Mark articles as favorites with the S key, **Item > Favorite**, or the star on a list row or in the article header. **Favorites (n)**, under All Items, lists favorites from every feed. Favorites are not removed by retention, and removing a feed keeps its favorites.
- Mute case-insensitive whole-word keywords and phrases across all feeds.
- **Domain blocking and an optional news preset are included in v0.1.** Blocking a domain also blocks its subdomains. The preset is off unless you choose it.
- Check for signed updates from **Help > Check for Updates…**.

## Install

Download `zfeed_0.1.5_amd64.deb` for Ubuntu 24.04 amd64 from [GitHub Releases](https://github.com/sbj-ee/zfeed/releases). To verify it, also download `SHA256SUMS` and `SHA256SUMS.minisig`, then run:

```sh
minisign -V -p packaging/minisign.pub -m SHA256SUMS
sha256sum -c SHA256SUMS
sudo apt install ./zfeed_0.1.5_amd64.deb
```

The signature's trusted comment must be `zfeed v0.1.5 SHA256SUMS`. zfeed's minisign key ID is `D940E4A5EFD0515F`.

## Use

- **File > Add Feed…** (Ctrl+N) adds a feed from its URL. **File > Import OPML…** (Ctrl+O) imports subscriptions.
- `zfeed --import-opml subscriptions.opml` imports an OPML file from the command line and then opens the window. Combine it with `--database` to import into a different database.
- **Feed > Refresh All** refreshes every feed while the app is open. Use **Feed > Refresh Interval…** to change one feed's schedule.
- Select an article to read it and mark it read. **Item > Open in Browser** opens the original page.
- To limit Hacker News to stories above a point threshold, add an hnrss URL such as `https://hnrss.org/frontpage?points=100` and change the `points` value as needed. Third-party hnrss.org provides this feed.

### Mute and block rules

Open **View > Mute and Block Rules…**. A domain rule matches the article's link and the host of the feed itself, so a blocked news site is also hidden when an aggregator such as Hacker News links to it. Blocking `example.com` hides `www.example.com`, but not `example.com.example.org`.

The first time zfeed starts, it offers to add a list of mainstream news domains. The list is not added unless you accept. You can add it later and disable or remove any of its domains.

![First-run prompt for the optional news preset](docs/screenshots/first-run.png)

The status bar shows how many articles are hidden by rules. Click it to see those articles, the rules that hid them, and to show an article again. Hidden articles are kept, and removing or disabling a rule restores them.

![Articles hidden by rules](docs/screenshots/hidden.png)

![Mute and block rules](docs/screenshots/rules.png)

### Storage

Data is stored in `~/.local/share/zfeed/zfeed.db` (or under `XDG_DATA_HOME`). Read and hidden articles are deleted after 90 days, and unread articles after 180 days. Favorites are never deleted by this cleanup. You can use a different database with `zfeed --database /path/to/zfeed.db`.

## Build

On Ubuntu 24.04:

```sh
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-qpa-plugins libsqlite3-dev libsodium-dev pkg-config
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
cd build && cpack -G DEB
```

Tests run offscreen with an isolated home directory and use synthetic data and local test servers. For sanitizer checks, configure a separate build with `-DZFEED_SANITIZE=ON`.

The README screenshots use synthetic data. To regenerate them:

```sh
QT_QPA_PLATFORM=offscreen build/tests/zfeed_screenshots docs/screenshots
```

See [Releasing](docs/RELEASING.md) for the release process and [CHANGELOG.md](CHANGELOG.md) for changes.

## License

MIT. See [LICENSE](LICENSE).
