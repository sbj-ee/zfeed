#!/usr/bin/env bash
# Check a built .deb, then run the release gate and signing script on it with a
# throwaway key in a temporary copy of the release files.
#   scripts/check-package.sh [path/to/zfeed_<version>_amd64.deb]
# Without an argument, build a small synthetic package (used by CTest).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
fail() { echo "check-package: $*" >&2; exit 1; }

version=$(cat VERSION)
name="zfeed_${version}_amd64.deb"
if [[ $# -gt 1 ]]; then
  fail "usage: scripts/check-package.sh [package.deb]"
fi
if [[ $# -eq 1 ]]; then
  deb=$(realpath "$1")
  [[ -f "$deb" ]] || fail "missing $1"
  mkdir -p "$tmp/extracted"
  dpkg-deb -x "$deb" "$tmp/extracted"
  x="$tmp/extracted"
  [[ -x "$x/usr/bin/zfeed" ]] || fail "installed zfeed is missing or not executable"
  same() { cmp "$x/$1" "$2" || fail "package file /$1 is missing or differs from $2"; }
  same usr/share/applications/zfeed.desktop packaging/zfeed.desktop
  grep -qx 'Icon=zfeed' "$x/usr/share/applications/zfeed.desktop" || fail "desktop file does not use the zfeed icon"
  same usr/share/doc/zfeed/copyright LICENSE
  same usr/share/icons/hicolor/scalable/apps/zfeed.svg assets/icons/zfeed.svg
  for size in 16 24 32 48 64 128 256 512; do
    same "usr/share/icons/hicolor/${size}x${size}/apps/zfeed.png" "assets/icons/zfeed-icon-${size}.png"
  done
  key=$(grep -v '^untrusted comment:' packaging/minisign.pub)
  grep -aFq -- "$key" "$x/usr/bin/zfeed" || fail "packaged binary does not embed the public key"
else
  mkdir -p "$tmp/synthetic/DEBIAN" "$tmp/synthetic/usr/bin"
  printf 'Package: zfeed\nVersion: %s\nArchitecture: amd64\nMaintainer: Example <maintainer@example.com>\nDescription: Synthetic test package\n' \
    "$version" > "$tmp/synthetic/DEBIAN/control"
  printf 'synthetic\n' > "$tmp/synthetic/usr/bin/zfeed"
  deb="$tmp/$name"
  dpkg-deb --root-owner-group --build "$tmp/synthetic" "$deb" >/dev/null
fi
[[ "$(basename "$deb")" == "$name" ]] || fail "unexpected package file name $(basename "$deb")"

# Use a separate copy so the test never changes the repository's public key.
src="$tmp/src"
mkdir -p "$src/scripts" "$src/packaging" "$tmp/dist/zfeed-release-linux" "$tmp/empty"
cp -a scripts/sign-release.sh scripts/release-asset-gate.sh scripts/check-version.sh "$src/scripts/"
cp CMakeLists.txt VERSION CHANGELOG.md README.md "$src/"
cp "$deb" "$tmp/dist/zfeed-release-linux/$name"
dist="$tmp/dist"

gate="$src/scripts/release-asset-gate.sh"
"$gate" "$dist" "$version"
if "$gate" "$dist" "" 2>/dev/null; then fail "gate accepted a missing version"; fi
if "$gate" "$dist" "99.0.0" 2>/dev/null; then fail "gate accepted a missing package"; fi
cp "$deb" "$dist/extra.deb"
if "$gate" "$dist" "$version" 2>/dev/null; then fail "gate accepted an extra package"; fi
rm -f -- "$dist/extra.deb"

if ! command -v minisign >/dev/null 2>&1; then
  if [[ "${ZFEED_REQUIRE_MINISIGN:-0}" == "1" || $# -eq 1 ]]; then
    fail "minisign is required"
  fi
  echo "check-package: signing checks skipped because minisign is not installed"
  exit 0
fi

password=$(head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n')
printf '%s\n%s\n' "$password" "$password" |
  minisign -G -p "$src/packaging/minisign.pub" -s "$tmp/test.key" >/dev/null 2>&1
export MINISIGN_SECRET_KEY
MINISIGN_SECRET_KEY=$(cat "$tmp/test.key")
export MINISIGN_PASSWORD="$password"

expect_failure() {
  local label=$1
  shift
  if "$@" >"$tmp/failure.log" 2>&1; then
    fail "signing succeeded with $label"
  fi
  [[ ! -e "$tmp/failed/SHA256SUMS.minisig" ]] || fail "signature created with $label"
}
sign="$src/scripts/sign-release.sh"
expect_failure "no key" env -u MINISIGN_SECRET_KEY "$sign" "$dist" "$tmp/failed" "v$version"
expect_failure "no password" env -u MINISIGN_PASSWORD "$sign" "$dist" "$tmp/failed" "v$version"
expect_failure "no tag" "$sign" "$dist" "$tmp/failed" ""
expect_failure "wrong tag" "$sign" "$dist" "$tmp/failed" "v99.0.0"
expect_failure "no package" "$sign" "$tmp/empty" "$tmp/failed" "v$version"
expect_failure "incorrect password" env MINISIGN_PASSWORD="incorrect" "$sign" "$dist" "$tmp/failed" "v$version"

"$sign" "$dist" "$tmp/out" "v$version"
minisign -V -H -q -p "$src/packaging/minisign.pub" -m "$tmp/out/SHA256SUMS" -x "$tmp/out/SHA256SUMS.minisig" >/dev/null
[[ "$(sed -n '3p' "$tmp/out/SHA256SUMS.minisig")" == "trusted comment: zfeed v$version SHA256SUMS" ]] ||
  fail "unexpected trusted comment"
[[ "$(cut -d ' ' -f 3- "$tmp/out/SHA256SUMS")" == "$name" ]] || fail "unexpected checksum entry"
(cd "$tmp/out" && sha256sum -c SHA256SUMS)
[[ "$(find "$tmp/out" -maxdepth 1 -type f | wc -l)" -eq 3 ]] || fail "unexpected release output"

printf '\n' >> "$tmp/out/SHA256SUMS"
if minisign -V -q -p "$src/packaging/minisign.pub" -m "$tmp/out/SHA256SUMS" -x "$tmp/out/SHA256SUMS.minisig" >/dev/null 2>&1; then
  fail "tampered checksums verified"
fi

# A key that differs from the embedded public key must not produce a release.
cp packaging/minisign.pub "$src/packaging/minisign.pub"
if "$sign" "$dist" "$tmp/mismatch" "v$version" >/dev/null 2>&1; then
  fail "signing accepted a key that does not match the public key"
fi
echo "check-package: OK ($name)"
