#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# This file is part of the rsyslog project, released under ASL 2.0.
# Verify the host-side logic of devtools/release/sister-lib-apk.sh, which
# packages our own libraries for the Alpine package archive targets from
# Alpine's aports APKBUILDs (the build itself needs an Alpine container and
# runs in .github/workflows/sister_lib_apk.yml):
# - package-version appends "_p1" only when Alpine packages the same
#   upstream version, and maps package release N to pkgrel N-1
# - plan keeps the build order of the graph whatever order the request
#   uses, skips versions published for every architecture (unless forced),
#   rebuilds a version published for only one architecture, and rejects
#   unknown libraries and malformed versions
# - fetch-index refuses an empty architecture list (a missing list once
#   made the plan rebuild versions that were already published)
# - prepare replaces pkgver, pkgrel and source with our release tarball,
#   keeps Alpine's patches only for the same upstream version, drops the
#   checksums, sets builddir when pkgver differs from the tarball's
#   directory, and guards autogen.sh and update_config_sub (which fails
#   when nothing needs an update) for release tarballs
# The oracle is the helper's output, exit status and the prepared files;
# published indexes are fake APKINDEX.tar.gz files, which is what the
# helper parses after fetch-index has verified the real ones.
set -eu

test_dir=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
srcdir="$test_dir" bash "$test_dir/diag.sh" solaris-subset-skip "${0##*/}"
helper="$test_dir/../devtools/release/sister-lib-apk.sh"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

fail() {
	echo "FAIL: $*" >&2
	exit 1
}

baseline="$work/baseline"
mkdir -p "$baseline/libestr" "$baseline/liblognorm" "$baseline/libfastjson"
cat > "$baseline/libestr/APKBUILD" <<'EOF'
pkgname=libestr
pkgver=0.1.11
pkgrel=4
subpackages="$pkgname-dev"
source="http://libestr.adiscon.com/files/download/libestr-$pkgver.tar.gz"
prepare() {
	default_prepare
	update_config_sub
}
build() {
	./configure --prefix=/usr
}
sha512sums="0ab9  libestr-0.1.11.tar.gz"
EOF
cat > "$baseline/liblognorm/APKBUILD" <<'EOF'
pkgname=liblognorm
pkgver=2.0.6
pkgrel=5
source="http://www.liblognorm.com/files/download/liblognorm-$pkgver.tar.gz
	parse-name-value-quoting-support.patch
	"
sha512sums="0b4e  liblognorm-2.0.6.tar.gz
0ceb  parse-name-value-quoting-support.patch"
EOF
echo patch > "$baseline/liblognorm/parse-name-value-quoting-support.patch"
cat > "$baseline/libfastjson/APKBUILD" <<'EOF'
pkgname=libfastjson
pkgver=1.2304.0
pkgrel=4
source="$pkgname-$pkgver.tar.gz::https://github.com/rsyslog/libfastjson/archive/v$pkgver.tar.gz"
prepare() {
	default_prepare
	./autogen.sh
}
sha512sums="
a43d  libfastjson-1.2304.0.tar.gz
"
EOF

# package-version
[ "$("$helper" package-version "$baseline" libestr 0.1.11)" = "0.1.11_p1 0" ] ||
	fail "same upstream version must get _p1"
[ "$("$helper" package-version "$baseline" libestr 0.1.11 3)" = "0.1.11_p1 2" ] ||
	fail "package release 3 must become pkgrel 2"
[ "$("$helper" package-version "$baseline" liblognorm 2.1.1)" = "2.1.1 0" ] ||
	fail "a newer upstream version must stay plain"
if "$helper" package-version "$baseline" libestr 0.1 0 2>/dev/null; then
	fail "package release 0 must be rejected"
fi

# plan: graph order, skipping published versions, forced builds
mkdir -p "$work/index/x86_64" "$work/index/aarch64"
make_index() {
	local arch="$1"
	shift
	mkdir -p "$work/idx-src"
	: > "$work/idx-src/APKINDEX"
	while [ "$#" -gt 0 ]; do
		printf 'C:Q1x=\nP:%s\nV:%s\nA:%s\n\n' "$1" "$2" "$arch" >> "$work/idx-src/APKINDEX"
		shift 2
	done
	tar -C "$work/idx-src" -czf "$work/index/$arch/APKINDEX.tar.gz" APKINDEX
}
make_index x86_64 libestr 0.1.11_p1-r0 liblognorm 2.1.1-r0
make_index aarch64 libestr 0.1.11_p1-r0
plan="$("$helper" plan alpine-3.24 "$baseline" "$work/index" \
	"liblognorm=2.1.1 libestr=0.1.11 libfastjson=1.2609.0" false 2>/dev/null | tr '\n' ' ')"
[ "$plan" = "libfastjson=1.2609.0 liblognorm=2.1.1 " ] ||
	fail "plan must skip libestr (published on all arches) and keep graph order, got: $plan"
plan="$("$helper" plan alpine-3.24 "$baseline" "$work/index" \
	"libestr=0.1.11 libestr=0.1.11-2" false 2>/dev/null | tr '\n' ' ')"
[ "$plan" = "libestr=0.1.11-2 " ] || fail "a new package release must be built, got: $plan"
plan="$("$helper" plan alpine-3.24 "$baseline" "$work/index" "libestr=0.1.11" true 2>/dev/null)"
[ "$plan" = "libestr=0.1.11" ] || fail "a forced plan must build published versions"
plan="$("$helper" plan alpine-3.24 "$baseline" - "libestr=0.1.11" false 2>/dev/null)"
[ "$plan" = "libestr=0.1.11" ] || fail "an empty prefix must build everything"
if "$helper" plan alpine-3.24 "$baseline" - "libjunk=1.0" false 2>/dev/null; then
	fail "an unknown library must be rejected"
fi
if "$helper" plan alpine-3.24 "$baseline" - "libestr=1.0-beta" false 2>/dev/null; then
	fail "a malformed version must be rejected"
fi
if "$helper" plan alpine-9.99 "$baseline" - "libestr=0.1.11" false 2>/dev/null; then
	fail "an unknown target must be rejected"
fi
[ "$("$helper" apk-versions "$baseline" libestr=0.1.11-2 liblognorm=2.1.1 | tr '\n' ' ')" = \
	"libestr=0.1.11_p1-r1 liblognorm=2.1.1-r0 " ] || fail "apk-versions output"

# prepare
mkdir -p "$work/sources"
for name in libestr-0.1.11 liblognorm-2.1.1 libfastjson-1.2609.0; do
	echo "$name" > "$work/sources/$name.tar.gz"
done
"$helper" prepare "$baseline" "$work/sources" "$work/prepared" \
	libestr=0.1.11 libfastjson=1.2609.0 liblognorm=2.1.1-2 2>/dev/null
estr="$work/prepared/main/libestr/APKBUILD"
grep -qx 'pkgver=0.1.11_p1' "$estr" || fail "libestr pkgver"
grep -qx 'pkgrel=0' "$estr" || fail "libestr pkgrel"
grep -qx 'builddir="$srcdir/libestr-0.1.11"' "$estr" || fail "libestr builddir"
grep -qx 'source="libestr-0.1.11.tar.gz' "$estr" || fail "libestr source"
! grep -q sha512sums "$estr" || fail "libestr checksums must be dropped"
grep -qx '	update_config_sub || :' "$estr" || fail "update_config_sub must tolerate current config.sub"
[ -f "$work/prepared/main/libestr/libestr-0.1.11.tar.gz" ] || fail "libestr tarball"
norm="$work/prepared/main/liblognorm/APKBUILD"
grep -qx 'pkgver=2.1.1' "$norm" || fail "liblognorm pkgver"
grep -qx 'pkgrel=1' "$norm" || fail "liblognorm pkgrel"
! grep -q 'parse-name-value' "$norm" || fail "patch of an older Alpine version must be dropped"
[ ! -e "$work/prepared/main/liblognorm/parse-name-value-quoting-support.patch" ] ||
	fail "dropped patch file must be removed"
! grep -q '^builddir=' "$norm" || fail "no builddir when pkgver equals the tarball version"
json="$work/prepared/main/libfastjson/APKBUILD"
grep -q '\[ -x ./configure \] || ./autogen.sh' "$json" || fail "autogen.sh guard"
grep -qx 'source="libfastjson-1.2609.0.tar.gz' "$json" || fail "libfastjson source"

# Same upstream version as Alpine keeps Alpine's patches.
sed -i 's/^pkgver=2.0.6/pkgver=2.1.1/' "$baseline/liblognorm/APKBUILD"
"$helper" prepare "$baseline" "$work/sources" "$work/prepared2" liblognorm=2.1.1 2>/dev/null
norm="$work/prepared2/main/liblognorm/APKBUILD"
grep -qx 'pkgver=2.1.1_p1' "$norm" || fail "liblognorm _p1"
grep -q 'parse-name-value-quoting-support.patch' "$norm" || fail "patch for the same version must stay"
[ -f "$work/prepared2/main/liblognorm/parse-name-value-quoting-support.patch" ] ||
	fail "kept patch file must be copied"
grep -qx 'builddir="$srcdir/liblognorm-2.1.1"' "$norm" || fail "liblognorm builddir with _p1"

# fetch-index without architectures must fail instead of returning an
# empty index set, which plan would read as "nothing published".
if "$helper" fetch-index https://example.invalid "$work/no-arch-index" \
	"$(printf '%064d' 0)" 2>/dev/null; then
	fail "fetch-index must refuse an empty architecture list"
fi
[ ! -e "$work/no-arch-index" ] || fail "fetch-index without architectures wrote output"

echo "sister-lib-apk host checks passed"
