#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     https://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# Copy the APK packages of one scheduled-stable release, unchanged, from a
# signed daily-stable repository (APK counterpart of
# scheduled-stable-import.py, which prints the arguments with
# "apk-args").  Runs inside an Alpine container.
#
# Usage:
#   apk-scheduled-stable-fetch.sh <out-dir> <key-file> <key-sha256> <version>
#       <target> <arch> <repo-url> <library-origins> [<repo-url> <library-origins>]...
#
# <repo-url> is the architecture directory holding APKINDEX.tar.gz.  The
# first repository must hold rsyslog <version> (upstream version, e.g.
# 8.2612.26); further ones only contribute libraries.  <library-origins> is a
# comma-separated list of origin package names whose newest build is copied
# along (may be empty).
#
# Trust chain: the key file must match <key-sha256>; APKINDEX.tar.gz must
# verify with it (apk verify); every package must verify with it as well,
# and its control checksum must equal the C: field of the signed index.
set -eu

die() {
	echo "apk-scheduled-stable-fetch: $*" >&2
	exit 1
}

[ "$#" -ge 8 ] || die "usage: <out-dir> <key-file> <key-sha256> <version> <target> <arch> <repo-url> <library-origins> [...]"
out="$1"
key="$2"
key_sha256="$3"
version="$4"
target="$5"
arch="$6"
shift 6

printf '%s\n' "$version" | grep -Eq '^8\.[0-9]{4}\.(0|[1-9][0-9]*)$' ||
	die "version $version is not an upstream rsyslog version like 8.2612.1"
[ ! -e "$out" ] || [ -z "$(ls -A "$out")" ] || die "output directory $out is not empty"
mkdir -p "$out"
[ "$(sha256sum "$key" | awk '{print $1}')" = "$key_sha256" ] ||
	die "key file $key does not match the pinned SHA-256"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/keys"
cp "$key" "$work/keys/rsyslog-alpine-archive.rsa.pub"
cp "$key" "$out/rsyslog-alpine-archive.rsa.pub"
: >"$work/selected"
: >"$work/sources"
first=true
rsyslog_version=

while [ "$#" -ge 2 ]; do
	url="${1%/}"
	libraries="$2"
	shift 2
	case "$url" in https://*) ;; *) die "refusing non-HTTPS URL $url" ;; esac
	index="$work/APKINDEX-$(printf '%s' "$url" | sha256sum | cut -c1-12).tar.gz"
	curl --proto '=https' --proto-redir '=https' -fsSL --retry 3 \
		-H 'Cache-Control: no-cache' -o "$index" "$url/APKINDEX.tar.gz"
	apk --keys-dir "$work/keys" verify "$index" >/dev/null ||
		die "$url/APKINDEX.tar.gz does not verify with the pinned key"
	tar -xOzf "$index" APKINDEX >"$work/APKINDEX"
	# name version origin checksum, one line per package
	awk -v RS='' -F '\n' '{
		p = v = o = c = ""
		for (i = 1; i <= NF; i++) {
			if ($i ~ /^P:/) p = substr($i, 3)
			if ($i ~ /^V:/) v = substr($i, 3)
			if ($i ~ /^o:/) o = substr($i, 3)
			if ($i ~ /^C:/) c = substr($i, 3)
		}
		if (p != "" && v != "" && o != "" && c != "") print p, v, o, c
	}' "$work/APKINDEX" >"$work/entries"
	chosen=
	if [ "$first" = true ]; then
		awk -v ver="$version" '$3 == "rsyslog" && index($2, ver "-r") == 1 { print $2 }' \
			"$work/entries" | sort -u -V >"$work/versions"
		[ -s "$work/versions" ] || die "no rsyslog $version build in $url"
		# Same-version rebuilds: promote the newest, which the daily serves.
		rsyslog_version="$(tail -n 1 "$work/versions")"
		awk -v ver="$rsyslog_version" '$3 == "rsyslog" && $2 == ver' "$work/entries" \
			>>"$work/selected.new"
		chosen="rsyslog=$rsyslog_version"
	fi
	for library in $(printf '%s' "$libraries" | tr ',' ' '); do
		newest=
		for candidate in $(awk -v o="$library" '$3 == o { print $2 }' "$work/entries" | sort -u); do
			if [ -z "$newest" ] || [ "$(apk version -t "$candidate" "$newest")" = '>' ]; then
				newest="$candidate"
			fi
		done
		[ -n "$newest" ] || continue
		awk -v o="$library" -v ver="$newest" '$3 == o && $2 == ver' "$work/entries" \
			>>"$work/selected.new"
		chosen="$chosen $library=$newest"
	done
	touch "$work/selected.new"
	while read -r name pkgver _origin checksum; do
		file="$name-$pkgver.apk"
		printf '%s\n' "$file" | grep -Eq '^[A-Za-z0-9][A-Za-z0-9._+~-]*\.apk$' ||
			die "unsafe package file name $file"
		if [ -e "$out/$file" ]; then
			grep -qF "$file $checksum " "$work/selected" ||
				die "$file is offered with different content by two repositories"
			continue
		fi
		curl --proto '=https' --proto-redir '=https' -fsSL --retry 3 \
			-o "$out/$file" "$url/$file"
		apk --keys-dir "$work/keys" verify "$out/$file" >/dev/null ||
			die "$file does not verify with the pinned key"
		rm -rf "$work/one"
		mkdir "$work/one"
		apk --keys-dir "$work/keys" index --no-warnings \
			-o "$work/one/APKINDEX.tar.gz" "$out/$file" >/dev/null
		actual="$(tar -xOzf "$work/one/APKINDEX.tar.gz" APKINDEX | sed -n 's/^C://p')"
		[ "$actual" = "$checksum" ] ||
			die "$file control checksum $actual does not match the signed index ($checksum)"
		printf '%s %s %s\n' "$file" "$checksum" "$url" >>"$work/selected"
	done <"$work/selected.new"
	rm -f "$work/selected.new"
	printf '%s %s %s\n' "$url" "$(sha256sum "$index" | awk '{print $1}')" "$chosen" >>"$work/sources"
	first=false
done
[ "$#" -eq 0 ] || die "repository arguments must come in pairs"
[ -n "$rsyslog_version" ] || die "no repository provided rsyslog"

python3 -I - "$out/import.json" "$target" "$arch" "$version" "$rsyslog_version" \
	"$work/sources" "$work/selected" <<'PY'
import hashlib, json, os, sys
out, target, arch, version, full, sources_file, selected_file = sys.argv[1:8]
sources = []
for line in open(sources_file, encoding="utf-8"):
    url, digest, *chosen = line.split()
    sources.append({"url": url, "index": url + "/APKINDEX.tar.gz", "index_sha256": digest,
                    "selected_sources": dict(c.split("=", 1) for c in chosen)})
packages = []
for line in open(selected_file, encoding="utf-8"):
    name, checksum, url = line.split()
    path = os.path.join(os.path.dirname(out), name)
    with open(path, "rb") as stream:
        sha = hashlib.sha256(stream.read()).hexdigest()
    packages.append({"file": name, "sha256": sha, "apk_checksum": checksum, "from": url})
record = {"format": "rsyslog-scheduled-stable-import v1", "target": target, "origin": "daily",
          "architecture": arch, "upstream_version": version, "rsyslog_package_version": full,
          "sources": sources, "packages": sorted(packages, key=lambda p: p["file"])}
with open(out, "w", encoding="utf-8") as stream:
    json.dump(record, stream, indent=2, sort_keys=True)
    stream.write("\n")
PY
printf '%s\n' "$rsyslog_version"
