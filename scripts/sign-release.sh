#!/usr/bin/env bash
# Assemble and sign release files. Refuses to continue without the signing secrets.
set -euo pipefail
dist="${1:?}"
out="${2:?}"
tag="${3:-}"
case "$dist" in /*) ;; *) dist="$PWD/$dist" ;; esac
case "$out" in /*) ;; *) out="$PWD/$out" ;; esac
cd "$(dirname "$0")/.."
fail() { echo "::error::$*" >&2; exit 1; }
[[ "$tag" =~ ^v[0-9]+[.][0-9]+[.][0-9]+$ ]] || fail "missing or invalid release tag"
version="${tag#v}"
scripts/check-version.sh --tag "$tag"
[[ -n "${MINISIGN_SECRET_KEY:-}" ]] || fail "secret MINISIGN_SECRET_KEY is not set; refusing to publish an unsigned release"
[[ -n "${MINISIGN_PASSWORD:-}" ]] || fail "secret MINISIGN_PASSWORD is not set; refusing to publish an unsigned release"
[[ -f packaging/minisign.pub ]] || fail "packaging/minisign.pub is missing"
scripts/release-asset-gate.sh "$dist" "$version"
package="zfeed_${version}_amd64.deb"
mkdir -p "$out"
cp "$dist/zfeed-release-linux/$package" "$out/$package"
tmp=$(mktemp -d)
trap 'rm -f -- "$tmp/minisign.key"; rmdir -- "$tmp"' EXIT
chmod 700 "$tmp"
(umask 077 && printf '%s\n' "$MINISIGN_SECRET_KEY" > "$tmp/minisign.key")
(cd "$out" && sha256sum "$package" > SHA256SUMS)
printf '%s\n' "$MINISIGN_PASSWORD" |
  minisign -S -s "$tmp/minisign.key" -m "$out/SHA256SUMS" -t "zfeed $tag SHA256SUMS" >/dev/null
minisign -V -p packaging/minisign.pub -m "$out/SHA256SUMS" -x "$out/SHA256SUMS.minisig"
for f in "$package" SHA256SUMS SHA256SUMS.minisig; do
  [[ -s "$out/$f" ]] || fail "missing release asset $f"
done
(cd "$out" && sha256sum -c SHA256SUMS)
