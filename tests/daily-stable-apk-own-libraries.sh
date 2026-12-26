#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# This file is part of the rsyslog project, released under ASL 2.0.
# Verify devtools/release/apk-own-libraries.py, which picks the packages of
# our own libraries that rsyslog's Alpine daily build installs and that its
# publication carries in rsyslog's own index:
# - resolve takes, per origin, every package of the newest version only
#   (an old subpackage that the newest version no longer builds is left
#   out); "_p1" sorts above the plain version and -r1 above -r0
# - resolve fails when the architectures list different packages, or when
#   an index is missing (library channel never published)
# - fetch refuses plain HTTP and pins that are not in the index before it
#   downloads anything
# The oracle is the helper's output and exit status.  The indexes are made
# here and signed with a throwaway key by apk-host-sign.py; resolve itself
# does not check signatures (apk-previous-index.sh verified the real ones).
set -eu

test_dir=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
srcdir="$test_dir" bash "$test_dir/diag.sh" solaris-subset-skip "${0##*/}"
release_dir="$test_dir/../devtools/release"
helper="$release_dir/apk-own-libraries.py"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

fail() {
	echo "FAIL: $*" >&2
	exit 1
}

command -v openssl >/dev/null || { echo "SKIP: openssl is missing"; exit 77; }
(umask 077; openssl genrsa -out "$work/test.rsa" 2048 2>/dev/null)

# make_index <arch> <entries file>: a signed APKINDEX.tar.gz from stanzas
make_index() {
	mkdir -p "$work/index/$1" "$work/stage"
	cp "$2" "$work/stage/APKINDEX"
	tar -C "$work/stage" -czf "$work/index/$1/APKINDEX.tar.gz" APKINDEX
	python3 -I "$release_dir/apk-host-sign.py" sign --key-file "$work/test.rsa" \
		test.rsa.pub "$work/index/$1/APKINDEX.tar.gz"
}

stanza() {
	printf 'C:Q1AAAAAAAAAAAAAAAAAAAAAAAAAAA=\nP:%s\nV:%s\nA:%s\nS:1\no:%s\n\n' "$1" "$2" "$3" "$4"
}

for arch in x86_64 aarch64; do
	{
		stanza libestr 0.1.11-r0 "$arch" libestr
		stanza libestr 0.1.11_p1-r0 "$arch" libestr
		stanza libestr-dev 0.1.11_p1-r0 "$arch" libestr
		stanza librelp 2.0.1-r0 "$arch" librelp
		stanza librelp-static 2.0.1-r0 "$arch" librelp
		stanza librelp 2.0.1-r1 "$arch" librelp
		stanza librelp-dev 2.0.1-r1 "$arch" librelp
	} > "$work/entries-$arch"
	make_index "$arch" "$work/entries-$arch"
done

python3 -I "$helper" resolve "$work/index" x86_64 aarch64 > "$work/pins" ||
	fail "resolve failed"
cat > "$work/expected" <<'EOF'
libestr-dev=0.1.11_p1-r0
libestr=0.1.11_p1-r0
librelp-dev=2.0.1-r1
librelp=2.0.1-r1
EOF
cmp -s "$work/pins" "$work/expected" || {
	diff -u "$work/expected" "$work/pins" >&2
	fail "resolve must pick every package of the newest version per origin"
}

# A package only one architecture has must fail.
stanza libestr-dbg 0.1.11_p1-r0 aarch64 libestr >> "$work/entries-aarch64"
make_index aarch64 "$work/entries-aarch64"
if python3 -I "$helper" resolve "$work/index" x86_64 aarch64 >/dev/null 2>&1; then
	fail "architectures with different packages must fail"
fi

if python3 -I "$helper" resolve "$work/index" x86_64 s390x >/dev/null 2>&1; then
	fail "a missing index must fail"
fi

if python3 -I "$helper" fetch http://example.invalid "$work/index" "$work/test.rsa" \
	"$work/out" x86_64 libestr=0.1.11_p1-r0 >/dev/null 2>&1; then
	fail "fetch must refuse plain HTTP"
fi
if python3 -I "$helper" fetch https://example.invalid "$work/index" "$work/test.rsa" \
	"$work/out" x86_64 libestr=9.9-r0 2>"$work/err"; then
	fail "fetch must refuse a pin that is not in the index"
fi
grep -q 'not in the x86_64 library index' "$work/err" || fail "unknown pin message"

echo "apk-own-libraries checks passed"
