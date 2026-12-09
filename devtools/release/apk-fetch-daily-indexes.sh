#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Verify the exact APK index bytes that will be passed to apk index --merge.
set -euo pipefail

fail() { printf 'APK archive: %s\n' "$*" >&2; exit 1; }

url="${1:?archive URL required}"
output="${2:?output directory required}"
artifacts="${3:?artifact directory required}"
fingerprint="${4:?public key SHA-256 required}"
candidate="${5:?candidate version required}"
[[ "$url" == https://* ]] || fail "HTTPS is required"
[[ "$fingerprint" =~ ^[0-9a-f]{64}$ ]] || fail "invalid public key SHA-256"
[ ! -e "$output" ] || fail "output directory already exists"

tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/keys"
key=rsyslog-alpine-archive.rsa.pub
cp "$artifacts/x86_64/$key" "$tmp/keys/$key"
printf '%s  %s\n' "$fingerprint" "$tmp/keys/$key" | sha256sum -c -
cmp "$tmp/keys/$key" "$artifacts/aarch64/$key"

fetch() {
	# A transport failure is never interpreted as an empty archive.
	curl --proto '=https' --max-time 60 --retry 2 -sS -H 'Cache-Control: no-cache' \
		-o "$2" -w '%{http_code}' "$url/$1"
}
status="$(fetch publication-status.json "$tmp/status")"
case "$status" in
	200|404) ;;
	*) fail "unexpected HTTP $status for publication-status.json" ;;
esac
for arch in x86_64 aarch64; do
	mkdir -p "$tmp/indexes/$arch"
	index="$tmp/indexes/$arch/APKINDEX.tar.gz"
	code="$(fetch "$arch/APKINDEX.tar.gz" "$index")"
	case "$status:$code" in
		404:404)
			rm -- "$index"
			continue
			;;
		200:200) ;;
		*) fail "inconsistent archive state: status=$status, $arch index=$code" ;;
	esac
	apk --keys-dir "$tmp/keys" verify "$index"
	tar -xOzf "$index" APKINDEX >"$tmp/packages"
	awk -v RS='' -F '\n' '
		{ name = ""; version = ""; for (i = 1; i <= NF; i++) {
			if ($i ~ /^P:/) name = substr($i, 3)
			if ($i ~ /^V:/) version = substr($i, 3)
		}
		if (name == "rsyslog" && version != "") print version
		}' "$tmp/packages" >"$tmp/versions"
	[ -s "$tmp/versions" ] || fail "published $arch index contains no rsyslog versions"
	while IFS= read -r previous; do
		[ "$(apk version -t "$candidate" "$previous")" = '>' ] ||
			fail "$candidate is not newer than $previous in $arch"
	done <"$tmp/versions"
done
cp -R "$tmp/indexes" "$output"
