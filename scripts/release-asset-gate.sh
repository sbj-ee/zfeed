#!/usr/bin/env bash
# Require exactly the Linux .deb for this version.
set -euo pipefail
dist="${1:?missing dist}"
version="${2:-}"
fail() {
  echo "::error::$*" >&2
  if [[ -d "$dist" ]]; then
    echo "Contents of $dist:" >&2
    find "$dist" -print | LC_ALL=C sort >&2 || true
  else
    echo "Contents unavailable: $dist does not exist or is not a directory" >&2
  fi
  exit 1
}
[[ "$version" =~ ^[0-9]+[.][0-9]+[.][0-9]+$ ]] || fail "missing or invalid release version"
linux="zfeed-release-linux/zfeed_${version}_amd64.deb"
[[ -f "$dist/$linux" && -s "$dist/$linux" && ! -L "$dist/$linux" ]] || fail "missing package $dist/$linux"
count=$(find "$dist" -type f | wc -l)
[[ "$count" -eq 1 ]] || fail "expected exactly one package in $dist, found $count"
[[ "$(dpkg-deb -f "$dist/$linux" Package)" == "zfeed" ]] || fail "package is not zfeed"
[[ "$(dpkg-deb -f "$dist/$linux" Version)" == "$version" ]] || fail "package version does not match $version"
[[ "$(dpkg-deb -f "$dist/$linux" Architecture)" == "amd64" ]] || fail "package is not amd64"
echo "release-asset-gate: OK ($version)"
