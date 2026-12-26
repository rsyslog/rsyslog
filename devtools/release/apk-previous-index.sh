#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# Fetch the published APKINDEX of every architecture of an APK channel and
# verify its signature on the host (devtools/release/apk-host-sign.py).
#
# Usage: apk-previous-index.sh <channel-url> <public-key> <out-dir> <arch>...
#
# Writes <out-dir>/<arch>/APKINDEX.tar.gz.  A channel that was never
# published (publication-status.json and all indexes answer 404) yields no
# index files; any other missing file or transport failure is an error, so
# a broken download is never read as an empty channel.
set -euo pipefail

fail() { printf 'apk-previous-index: %s\n' "$*" >&2; exit 1; }

url="${1:?channel URL required}"
public_key="${2:?public key required}"
out="${3:?output directory required}"
shift 3
[ "$#" -gt 0 ] || fail "at least one architecture required"
[[ "$url" == https://* ]] || fail "HTTPS is required"
helper="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/apk-host-sign.py"

fetch() {
	curl --proto '=https' --max-time 60 --retry 2 -sS -H 'Cache-Control: no-cache' \
		-o "$2" -w '%{http_code}' "$url/$1"
}

mkdir -p "$out"
status="$(fetch publication-status.json "$out/publication-status.json")"
rm -f "$out/publication-status.json"
case "$status" in
	200|404) ;;
	*) fail "unexpected HTTP $status for publication-status.json" ;;
esac
for arch in "$@"; do
	[[ "$arch" =~ ^[a-z0-9_]+$ ]] || fail "invalid architecture $arch"
	mkdir -p "$out/$arch"
	index="$out/$arch/APKINDEX.tar.gz"
	code="$(fetch "$arch/APKINDEX.tar.gz" "$index")"
	case "$status:$code" in
		404:404) rm -f "$index" ;;
		200:200) python3 -I "$helper" verify "$public_key" "$index" ;;
		*) fail "inconsistent channel state: status=$status, $arch index=$code" ;;
	esac
done
