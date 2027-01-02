# Changelog

All notable changes to zfeed are documented here.

## [0.1.5] — 2027-01-02

### Fixed

- Read articles are easier to tell apart in the item list. Every row now uses the same two-line layout: the title, then a smaller italic line with the feed name and date. Read titles are light gray and clearly readable instead of the same dim gray as the line below, and the feed and date line is smaller, italic, and more muted, so each item stands apart from the next.
- The feed and date line is always shown. When it is too long for the list, the feed name is shortened in the middle and the date is always shown in full.
- Item list rows have the same height, even padding above and below the text, a subtle divider under each row, and faint alternating row backgrounds. Long titles are shortened at the end instead of wrapping or scrolling sideways.
- In the feed list, feeds and folders with nothing unread are only slightly dimmed, so they stay easy to read when everything is read.

## [0.1.4] — 2027-01-01

### Added

- Favorites. Press S, choose **Item > Favorite**, or click the star on a list row or in the article header to mark an item as a favorite. A favorite shows a gold star; other items show a subtle outline star.
- **Favorites (n)** appears under All Items in the left pane and lists favorited items from every feed.
- Favorites are kept when items are marked read, including **Mark All as Read**, and they are not removed by retention. Removing a feed keeps its favorited items, which stay under Favorites. Adding that feed again restores it with those favorites.
- Mute and block rules still apply to favorites. A favorited item that a rule hides stays a favorite, but it is hidden from Favorites and is not included in the Favorites count until it is shown again.

## [0.1.3] — 2027-01-01

### Fixed

- Plain-text articles, such as mailing-list posts, keep their line breaks and spacing instead of collapsing into one paragraph. Text laid out in columns is shown in a monospace font so the columns stay aligned.

### Added

- Bare URLs and email addresses in articles are clickable. They open in the system browser or mail client.
- An "Open original" link next to the article title opens the item's page in the browser.
- Article styling: a readable maximum line width, more line spacing, and link colors that stay readable in dark and light themes.
- Read and unread articles are easier to tell apart. Unread articles have bright, bold titles and a small accent dot; read articles are dimmed gray. In the feed list, unread counts use the accent color, and feeds with nothing unread are dimmed.

## [0.1.2] — 2027-01-01

### Fixed

- Keep the menu bar inside the zfeed window on Linux. When a desktop global-menu service (com.canonical.AppMenu.Registrar) is on the session bus, Qt moved the menu bar out of the window, and on desktops that do not display global menus no menu bar appeared at all.

### Added

- Ctrl+O opens **File > Import OPML…**.
- When there are no feeds, the feed list shows "No feeds yet, use File > Import OPML or Add Feed".
- `--import-opml <file>` imports an OPML file into the database (or the one given with `--database`), reports how many feeds were added on standard error, and then opens the window.

## [0.1.1] — 2026-12-31

### Fixed

- Download the Linux package into an explicit directory in the release workflow, and print the downloaded files if the release asset check fails.

0.1.0 was never published because of this bug: the release workflow placed the single downloaded artifact directly in `dist/`, while the asset check expected it in `dist/zfeed-release-linux/`.

## [0.1.0] — 2026-12-31

Not published due to the release workflow bug fixed in 0.1.1.

### Added

- Initial Linux release: add RSS and Atom feeds by URL, import OPML, and refresh manually or on a schedule.
- Three-pane reader with sanitized HTML, blocked remote images, and read state.
- Global keyword and phrase muting, with a hidden-article counter and a list of hidden articles.
- Domain blocking, including subdomains, and an opt-in mainstream news preset offered at first run. The preset is off by default.
- Built-in updater that verifies minisign signatures, and a release workflow for signed Linux `.deb` packages.
