#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# This file is part of the rsyslog project, released under ASL 2.0.
# Check the planning logic of devtools/release/sister-lib-deb.sh, which
# packages the project's own libraries as .deb packages:
# - its build order (DEB_LIBRARIES) follows .github/package-build-graph.yml
# - package-version sorts our packages above the distribution's: a newer
#   upstream gets "<upstream>-0+rsyslogN~<tag>", the same upstream gets the
#   distribution's version plus "+rsyslogN~<tag>" (also above the old
#   Adiscon PPA versions), an older upstream is refused
# - plan skips libraries whose upstream version is already published,
#   rebuilds libraries that need a rebuilt one with the next free revision
#   and prints everything in build order
# - prerequisites fetches the newest published library and -dev packages of
#   libraries that a partial build needs but does not rebuild (checked by
#   SHA-256 against the index; a file:// URL stands in for the archive) and
#   fails when such a library was never published
# - import copies the published library packages that a daily-stable index
#   does not list yet, checked by SHA-256, and refuses tampered files
# The oracle is the exact helper output compared with the expected strings
# and dpkg's own version comparison; it needs bash, awk and dpkg.
set -eu

test_dir=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
srcdir="$test_dir" bash "$test_dir/diag.sh" solaris-subset-skip "${0##*/}"
repo_dir="$test_dir/.."
helper="$repo_dir/devtools/release/sister-lib-deb.sh"
graph="$repo_dir/.github/package-build-graph.yml"
command -v dpkg >/dev/null 2>&1 || { echo "SKIP: dpkg is required"; exit 77; }
[ -f "$graph" ] || { echo "SKIP: no package build graph"; exit 77; }

fail() {
	echo "FAIL: $*" >&2
	exit 1
}

expect() {
	local want="$1" got="$2" what="$3"
	[ "$got" = "$want" ] || fail "$what: expected '$want', got '$got'"
}

# Build order: every library comes after all libraries it needs.
order="$(sed -n 's/^DEB_LIBRARIES="\(.*\)"$/\1/p' "$helper")"
[ -n "$order" ] || fail "DEB_LIBRARIES not found"
seen=" "
for lib in $order; do
	for other in $order; do
		# $lib needs $other: $other must already be built.
		if "$helper" dependents "$other" | grep -qx "$lib"; then
			case "$seen" in
				*" $other "*) ;;
				*) fail "$lib is built before $other, which it needs" ;;
			esac
		fi
	done
	seen="$seen$lib "
done

# Package versions.
v="$("$helper" package-version ubuntu-26.04 libfastjson 1.2609.0 1 1.2304.0-2build1)"
expect "1.2609.0-0+rsyslog1~ubuntu26.04" "$v" "newer upstream"
dpkg --compare-versions "$v" gt 1.2304.0-2build1 || fail "$v does not sort above the distribution"

v="$("$helper" package-version debian-12 libestr 0.1.11 1 0.1.11-1)"
expect "0.1.11-1+rsyslog1~deb12" "$v" "same upstream"
dpkg --compare-versions "$v" gt 0.1.11-1 || fail "$v does not sort above 0.1.11-1"

v="$("$helper" package-version ubuntu-24.04 libestr 0.1.11 2 0.1.11-1build1)"
expect "0.1.11-1build1+rsyslog2~ubuntu24.04" "$v" "same upstream, PPA target"
dpkg --compare-versions "$v" gt 0.1.11-0adiscon1noble1 || fail "$v does not sort above the old PPA"
dpkg --compare-versions "$v" gt 0.1.11-1build1+rsyslog1~ubuntu24.04 || fail "revision 2 does not sort above 1"

v="$("$helper" package-version debian-13 liblogging 1.0.8 1 -)"
expect "1.0.8-0+rsyslog1~deb13" "$v" "no distribution package"

v="$("$helper" package-version debian-13 librelp 2.0.1 1 1:1.11.0-1)"
expect "1:2.0.1-0+rsyslog1~deb13" "$v" "epoch is kept"

if "$helper" package-version debian-13 librelp 1.10.0 1 1.11.0-1 2>/dev/null; then
	fail "an upstream older than the distribution's was accepted"
fi

# Plan against a published index.
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/dists/trixie/main/source"
cat > "$work/dists/trixie/main/source/Sources" <<'EOF'
Package: libestr
Version: 0.1.11-2+rsyslog1~deb13

Package: liblognorm
Version: 2.1.1-0+rsyslog1~deb13

Package: libfastjson
Version: 1.2304.0-2+rsyslog1~deb13
EOF
xz -9 "$work/dists/trixie/main/source/Sources" 2>/dev/null ||
	gzip -k "$work/dists/trixie/main/source/Sources"

got="$("$helper" plan debian-13 "$work" "libestr=0.1.11 libfastjson=1.2609.0" false 2>/dev/null | tr '\n' ' ')"
expect "libfastjson=1.2609.0-1 liblognorm=2.1.1-2 " "$got" "plan with rebuild"

got="$("$helper" plan debian-13 "$work" "librelp=2.0.1" false 2>/dev/null | tr '\n' ' ')"
expect "librelp=2.0.1-1 " "$got" "plan without dependents"

got="$("$helper" plan debian-13 "$work" "libestr=0.1.11" true 2>/dev/null | tr '\n' ' ')"
expect "libestr=0.1.11-2 liblognorm=2.1.1-2 " "$got" "forced plan"

got="$("$helper" plan debian-13 "$work" "liblognorm=2.1.1-5" false 2>/dev/null | tr '\n' ' ')"
expect "liblognorm=2.1.1-5 " "$got" "explicit revision"

if ! command -v curl >/dev/null 2>&1; then
	# The helper downloads with curl; minimal CI images lack it.
	echo "sister-lib-deb.sh checks passed (prerequisites skipped: no curl)"
	exit 0
fi

# Prerequisites of a partial build: liblognorm alone needs our libestr and
# libfastjson.  Two libestr versions are published; the newest one wins.
pool="$work/pool/main/r/rsyslog-libs"
mkdir -p "$pool" "$work/dists/trixie/main/binary-amd64"
for f in libestr0_0.1.11-2+rsyslog1~deb13_amd64.deb \
	libestr0_0.1.11-2+rsyslog2~deb13_amd64.deb \
	libestr-dev_0.1.11-2+rsyslog2~deb13_amd64.deb \
	libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb \
	libfastjson-dev_1.2609.0-0+rsyslog1~deb13_amd64.deb; do
	echo "$f" > "$pool/$f"
done
stanza() {
	local file="$1" package="$2" source="$3" version="$4" section="$5"
	printf 'Package: %s\n' "$package"
	[ "$source" = "$package" ] || printf 'Source: %s\n' "$source"
	printf 'Version: %s\nArchitecture: amd64\nSection: %s\n' "$version" "$section"
	printf 'Filename: pool/main/r/rsyslog-libs/%s\nSHA256: %s\n\n' "$file" \
		"$(sha256sum "$pool/$file" | awk '{ print $1 }')"
}
{
	stanza libestr0_0.1.11-2+rsyslog1~deb13_amd64.deb libestr0 libestr 0.1.11-2+rsyslog1~deb13 libs
	stanza libestr0_0.1.11-2+rsyslog2~deb13_amd64.deb libestr0 libestr 0.1.11-2+rsyslog2~deb13 libs
	stanza libestr-dev_0.1.11-2+rsyslog2~deb13_amd64.deb libestr-dev libestr 0.1.11-2+rsyslog2~deb13 libdevel
	stanza libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb libfastjson4 libfastjson 1.2609.0-0+rsyslog1~deb13 libs
	stanza libfastjson-dev_1.2609.0-0+rsyslog1~deb13_amd64.deb libfastjson-dev libfastjson 1.2609.0-0+rsyslog1~deb13 libdevel
} > "$work/dists/trixie/main/binary-amd64/Packages"

"$helper" prerequisites "$work" trixie "file://$work" "$work/prereq" amd64 "liblognorm=2.1.1-2" 2>"$work/prereq.err" ||
	fail "prerequisites of liblognorm failed: $(cat "$work/prereq.err")"
got="$(cd "$work/prereq/amd64" && ls | tr '\n' ' ')"
expect "libestr-dev_0.1.11-2+rsyslog2~deb13_amd64.deb libestr0_0.1.11-2+rsyslog2~deb13_amd64.deb libfastjson-dev_1.2609.0-0+rsyslog1~deb13_amd64.deb libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb " \
	"$got" "prerequisites of liblognorm"

"$helper" prerequisites "$work" trixie "file://$work" "$work/none" amd64 "libestr=0.1.11-3 libfastjson=1.2609.0-2 liblognorm=2.1.1-3" 2>"$work/none.err" ||
	fail "prerequisites of a complete chain failed: $(cat "$work/none.err")"
[ -z "$(ls -A "$work/none")" ] || fail "a complete chain fetched prerequisites"

echo tampered > "$pool/libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb"
if "$helper" prerequisites "$work" trixie "file://$work" "$work/bad" amd64 "liblognorm=2.1.1-2" 2>/dev/null; then
	fail "a package that does not match the index was accepted"
fi

# A needed library that was never published must stop the build.
mkdir -p "$work/nofj/dists/trixie/main/binary-amd64"
awk -v RS= -v ORS='\n\n' '!/libfastjson/' "$work/dists/trixie/main/binary-amd64/Packages" \
	> "$work/nofj/dists/trixie/main/binary-amd64/Packages"
if "$helper" prerequisites "$work/nofj" trixie "file://$work" "$work/missing" amd64 "liblognorm=2.1.1-2" 2>/dev/null; then
	fail "an unpublished prerequisite was accepted"
fi

# Import into a daily-stable index that already lists libestr0.
echo "libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb" > "$pool/libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb"
state="$work/state"
for f in libestr0_0.1.11-2+rsyslog2~deb13_amd64.deb libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb; do
	package="${f%%_*}"
	version="${f#*_}"
	version="${version%_*}"
	echo "amd64 $package $version $(sha256sum "$pool/$f" | awk '{ print $1 }') pool/main/r/rsyslog-libs/$f"
done > "$state"
mkdir -p "$work/daily/dists/trixie/main/binary-amd64"
printf 'Package: libestr0\nVersion: 0.1.11-2+rsyslog2~deb13\nArchitecture: amd64\n\n' \
	> "$work/daily/dists/trixie/main/binary-amd64/Packages"
"$helper" import "file://$work" "$state" "$work/daily" trixie amd64 "$work/imported" 2>"$work/import.err" ||
	fail "import failed: $(cat "$work/import.err")"
got="$(cd "$work/imported" && ls | tr '\n' ' ')"
expect "libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb " "$got" "import skips listed packages"

echo tampered > "$pool/libfastjson4_1.2609.0-0+rsyslog1~deb13_amd64.deb"
if "$helper" import "file://$work" "$state" "$work/daily" trixie amd64 "$work/imported-bad" 2>/dev/null; then
	fail "import accepted a package that does not match the index"
fi

echo "sister-lib-deb.sh checks passed"
