# Changelog

All notable changes to zfeed are documented here.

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
