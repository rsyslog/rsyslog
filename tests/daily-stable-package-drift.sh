#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# This file is part of the rsyslog project, released under ASL 2.0.
# Verify the daily-stable safeguards against native-baseline drift:
#
# - upstream_patch_detect.py recognizes distribution backports from each
#   supported header form (DEP-3 Origin, backport note, subject match, and
#   abbreviated hashes) and rejects short generic subjects, ambiguous
#   abbreviations, free-text DEP-3 commit mentions, and reverted commits.  The oracle is the CLI exit status.
# - The Debian quilt loop skips an unlisted patch that fails to apply only when
#   the detector proves it upstream; an unproven failing patch still fails.
#   This part needs quilt and the .github CI helper and is skipped without them.
# - A checksum-pinned Debian schema patch refresh preserves database ownership,
#   idempotent MySQL tables, and upstream BIGINT IDs, and rejects native drift.
# - rpm-disable-optional-modules.py disables listed modules after %configure
#   and rejects a native spec that enables one explicitly, while accepting
#   the --enable-MODULE=no disable spelling.
# - check-optional-module-policy.py accepts the repository and rejects an
#   auto-enabled configure option that no target policy covers, so a new
#   module fails its own pull request instead of the nightly package builds.
#   The policies are not distributed, so a distribution tarball skips this.
# - A policy install-manifest addition creates the manifest of a binary
#   package that the baseline declares without one (the PPA packaging
#   published such packages empty), and still rejects a manifest whose
#   package the control file does not declare.  The oracle is the manifest
#   content and the helper's exit status.
# - package-feature-overlay.py turns the feature contract into Debian
#   packaging.  A small native-layout fixture checks that several modules
#   share one bundle package (one control stanza, one manifest), that the
#   former one-module package names become Provides/Conflicts/Replaces, that
#   a native "--disable-" line gives way to the contract, that a module
#   behind a native wildcard manifest entry or without its optional build
#   dependency is left out, and that the profile packages depend on the
#   packages that really ship their modules and list those modules for the
#   smoke test.  A second fixture that still declares a former one-module
#   package must get no bundle at all.  The oracle is the generated control,
#   rules and manifest text; nothing is built.
# - The same overlay on an RPM spec: without --addons the output has only
#   the original module packages and the fixed profile lists (existing
#   targets must not change), and with it a small Fedora-like fixture gets
#   one bundle package with Provides/Obsoletes for the former names, leaves
#   natively packaged modules where they are, requires a conditionally
#   built package under the same %if, and installs the profile module
#   lists.  The oracle is the generated spec text; nothing is built.
# - Alpine prepare-sources handles an APKBUILD with no autoconf dependency
#   and a bare release URL. Check the resulting dependency, local source URL,
#   version fields, and repacked source tarball.  An older APKBUILD without
#   the omotel plugin line and option (Alpine 3.23) still gets omotel and
#   the add-on modules through fallback anchors, its rsyslog-tls package is
#   renamed to rsyslog-gnutls (providing the old name), and a native backport
#   the source already contains with shifted context is dropped.  A reviewed
#   backport listed under integrated_baseline_patches is dropped only when
#   its pinned upstream commit is in the packaged history and not reverted.
set -eu

test_dir=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
repo_dir="$test_dir/.."
detect="$repo_dir/devtools/release/upstream_patch_detect.py"
disable="$repo_dir/devtools/release/rpm-disable-optional-modules.py"
guard="$repo_dir/devtools/release/check-optional-module-policy.py"
work_dir="./daily-stable-package-drift-work.$$"

python3 -c 'import sys; sys.exit(sys.version_info < (3, 6))' >/dev/null 2>&1 || exit 77

cleanup() {
	rm -rf -- "$work_dir"
}
trap cleanup EXIT HUP INT TERM
mkdir -p "$work_dir"

# These Repo Daily helpers are not shipped in release tarballs.
if [ -f "$repo_dir/devtools/release/daily-rpm-version.sh" ] &&
	command -v bash >/dev/null 2>&1 &&
	python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))'; then
	for variant in fedora:.fc44 amazonlinux:.amzn2023 opensuse:.lp160; do
		producer=${variant%:*}
		suffix=${variant#*:}
		result=$(
			GITHUB_RUN_NUMBER=12 GITHUB_RUN_ATTEMPT=2 GITHUB_OUTPUT= \
				RSYSLOG_BUILD_DATE=20261209 \
				bash "$repo_dir/devtools/release/$producer-daily-stable.sh" version
		)
		[ "$result" = "8.2612.9-12002.adiscon1$suffix" ]
	done
fi

index="$work_dir/upstream-commits.txt"
# Two hashes share the prefix aaaaaaaaaa to exercise ambiguous abbreviations.
printf '%s %s\n' \
	aaaaaaaaaa111111111111111111111111111111 'rainerscript: align replace sizing rewind' \
	aaaaaaaaaa222222222222222222222222222222 'fix build' \
	bbbbbbbbbb333333333333333333333333333333 'mmpstrucdata: support custom SD containers' \
	cccccccccc444444444444444444444444444444 'Revert "imfile: experimental watch mode"' \
	dddddddddd555555555555555555555555555555 'imfile: experimental watch mode' \
	>"$index"

expect_detect() {
	expected=$1
	shift
	printf '%b' "$*" >"$work_dir/case.patch"
	if python3 "$detect" "$index" "$work_dir/case.patch" >"$work_dir/case.out"; then
		actual=yes
	else
		actual=no
	fi
	if [ "$actual" != "$expected" ]; then
		echo "detector said '$actual', expected '$expected' for: $*" >&2
		cat "$work_dir/case.out" >&2
		exit 1
	fi
}

expect_detect yes 'Origin: upstream, https://github.com/rsyslog/rsyslog/commit/bbbbbbbbbb33\n---\n'
expect_detect yes 'Subject: mmpstrucdata fix\n\nPartial backport of commit bbbbbbbbbb333333\n---\n'
expect_detect yes 'From: someone\nSubject: [PATCH 2/3] rainerscript: align replace\n sizing rewind\n---\n'
expect_detect no 'Subject: fix build\n---\n'
expect_detect no 'Subject: other\n\n(cherry picked from commit aaaaaaaaaa)\n---\n'
expect_detect no 'Subject: local tweak\n---\n'
# A free-text commit mention inside a DEP-3 field is not an origin claim.
expect_detect no 'Origin: vendor, fixes a regression from commit bbbbbbbbbb33\n---\n'
# A commit that main later reverted is not integrated, by reference or subject.
expect_detect no 'Subject: x\n\n(cherry picked from commit dddddddddd55)\n---\n'
expect_detect no 'Subject: imfile: experimental watch mode\n---\n'
# A format-patch export hash from a distribution branch is not an upstream
# claim: an unresolved one falls back to the subject check (Leap, #7752).
expect_detect yes 'From eeeeeeeeee666666666666666666666666666666 Mon Sep 17 00:00:00 2001\nSubject: [PATCH] rainerscript: align replace sizing rewind\n---\n'
expect_detect yes 'From bbbbbbbbbb333333333333333333333333333333 Mon Sep 17 00:00:00 2001\nSubject: [PATCH] local wording\n---\n'
expect_detect no 'From eeeeeeeeee666666666666666666666666666666 Mon Sep 17 00:00:00 2001\nSubject: [PATCH] local tweak only\n---\n'
# An explicit cherry-pick reference that main lacks still fails, even with
# a matching subject.
expect_detect no 'Subject: rainerscript: align replace sizing rewind\n\n(cherry picked from commit eeeeeeeeee66)\n---\n'
# References after the header (inside the diff) are not evidence.
expect_detect no 'Subject: local tweak\n---\ndiff --git a/x b/x\n+(cherry picked from commit bbbbbbbbbb33)\n'

debian_helper="$repo_dir/.github/scripts/debian_package_build.sh"
if [ ! -f "$debian_helper" ]; then
	echo "Debian CI helper not present (distribution tarball); skipping Debian patch resolution checks"
elif command -v quilt >/dev/null 2>&1; then
	# resolve_patch_policy changes into the source tree; pass absolute paths.
	abs_work=$(cd "$work_dir" && pwd)
	src="$abs_work/debian-src"
	mkdir -p "$src/debian/patches"
	printf 'old\n' >"$src/file.txt"
	printf 'upstream\n' >"$src/fixed.txt"
	printf -- '--- a/file.txt\n+++ b/file.txt\n@@ -1 +1 @@\n-old\n+new\n' \
		>"$src/debian/patches/applies.patch"
	printf 'Subject: fixed\n\n(cherry picked from commit bbbbbbbbbb33)\n---\n--- a/fixed.txt\n+++ b/fixed.txt\n@@ -1 +1 @@\n-before\n+upstream\n' \
		>"$src/debian/patches/backport.patch"
	printf 'applies.patch\nbackport.patch\n' >"$src/debian/patches/series"
	: >"$work_dir/allowed.txt"
	: >"$work_dir/reasons.txt"
	output=$(RSYSLOG_UPSTREAM_COMMIT_INDEX="$abs_work/upstream-commits.txt" \
		bash "$debian_helper" resolve_patch_policy \
		"$src" "$abs_work/allowed.txt" "$abs_work/reasons.txt" strict 2>&1)
	printf '%s\n' "$output" | grep -F '::warning title=Debian patch already upstream::skipped backport.patch' >/dev/null
	test "$(cat "$src/debian/patches/series")" = 'applies.patch'

	printf 'Subject: local\n---\n--- a/fixed.txt\n+++ b/fixed.txt\n@@ -1 +1 @@\n-before\n+local\n' \
		>"$src/debian/patches/local.patch"
	printf 'applies.patch\nlocal.patch\n' >"$src/debian/patches/series"
	if RSYSLOG_UPSTREAM_COMMIT_INDEX="$abs_work/upstream-commits.txt" \
		bash "$debian_helper" resolve_patch_policy \
		"$src" "$abs_work/allowed.txt" "$abs_work/reasons.txt" strict >"$work_dir/quilt.out" 2>&1; then
		echo "unproven failing Debian patch was skipped" >&2
		exit 1
	fi
	grep -F "unexpected Debian patch failure 'local.patch'" "$work_dir/quilt.out" >/dev/null
else
	echo "quilt not installed; skipping Debian patch resolution checks"
fi


# The real Debian 13 patch must still apply after upstream widened MySQL IDs.
# The oracle checks applied SQL semantics, preserved BIGINT columns, unchanged
# series membership, and rejection of even harmless native-patch drift.
if [ -f "$repo_dir/.github/debian-daily-stable-13-policy.yml" ] && command -v quilt >/dev/null 2>&1; then
    abs_work=$(cd "$work_dir" && pwd)
    schema_src="$abs_work/schema-src"
    mkdir -p "$schema_src/debian/patches" "$schema_src/plugins/ommysql" "$schema_src/plugins/ompgsql"
    cp "$repo_dir/plugins/ommysql/createDB.sql" "$schema_src/plugins/ommysql/"
    cp "$repo_dir/plugins/ompgsql/createDB.sql" "$schema_src/plugins/ompgsql/"
    cat >"$schema_src/debian/patches/Don-t-create-a-database.patch" <<'NATIVE_PATCH'
From: Michael Biebl <biebl@debian.org>
Date: Thu, 13 Mar 2014 17:58:08 +0100
Subject: Don't create a database

dbconfig-common, which is used by rsyslog-mysql and rsyslog-pgsql, takes
care of creating the database for us.
---
 plugins/ommysql/createDB.sql | 6 ++----
 plugins/ompgsql/createDB.sql | 2 --
 2 files changed, 2 insertions(+), 6 deletions(-)

diff --git a/plugins/ommysql/createDB.sql b/plugins/ommysql/createDB.sql
index 6261284..9dc48de 100644
--- a/plugins/ommysql/createDB.sql
+++ b/plugins/ommysql/createDB.sql
@@ -1,6 +1,4 @@
-CREATE DATABASE Syslog;
-USE Syslog;
-CREATE TABLE SystemEvents
+CREATE TABLE IF NOT EXISTS SystemEvents
 (
         ID int unsigned not null auto_increment primary key,
         CustomerID bigint,
@@ -28,7 +26,7 @@ CREATE TABLE SystemEvents
         SystemID int NULL
 );
@
-CREATE TABLE SystemEventsProperties
+CREATE TABLE IF NOT EXISTS SystemEventsProperties
 (
         ID int unsigned not null auto_increment primary key,
         SystemEventID int NULL ,
diff --git a/plugins/ompgsql/createDB.sql b/plugins/ompgsql/createDB.sql
index 2f1ade0..879a1b5 100644
--- a/plugins/ompgsql/createDB.sql
+++ b/plugins/ompgsql/createDB.sql
@@ -1,5 +1,3 @@
-CREATE DATABASE "Syslog" WITH ENCODING 'SQL_ASCII' TEMPLATE template0;
-\c Syslog;
 CREATE TABLE SystemEvents
 (
         ID serial not null primary key,
NATIVE_PATCH
    # Restore quilt's blank context line without source-file trailing whitespace.
    sed -i 's/^@$/ /' "$schema_src/debian/patches/Don-t-create-a-database.patch"
    printf '%s\n' Don-t-create-a-database.patch >"$schema_src/debian/patches/series"
    cp "$schema_src/debian/patches/Don-t-create-a-database.patch" "$abs_work/native-schema.patch"
    bash "$debian_helper" load_policy "$repo_dir/.github/debian-daily-stable-13-policy.yml" "$abs_work/schema-policy"
    # First reproduce the failure without the policy refresh; no allowlist entry
    # may hide this required downstream patch.
    if bash "$debian_helper" resolve_patch_policy "$schema_src" "$abs_work/allowed.txt" \
        "$abs_work/reasons.txt" strict >"$work_dir/schema-before.out" 2>&1; then
        echo "unrefreshed native schema patch unexpectedly applied" >&2
        exit 1
    fi
    grep -F "unexpected Debian patch failure 'Don-t-create-a-database.patch'" "$work_dir/schema-before.out" >/dev/null
    bash "$debian_helper" resolve_patch_policy "$schema_src" \
        "$abs_work/schema-policy/allowed_patch_skips.txt" \
        "$abs_work/schema-policy/allowed_patch_skips.reasons.txt" strict
    test "$(cat "$schema_src/debian/patches/series")" = Don-t-create-a-database.patch
    (cd "$schema_src" && QUILT_PATCHES=debian/patches quilt push --fuzz=0 -a)
    ! grep -E '^(CREATE DATABASE|USE |\\c )' "$schema_src"/plugins/*/createDB.sql
    test "$(grep -c '^CREATE TABLE IF NOT EXISTS ' "$schema_src/plugins/ommysql/createDB.sql")" -eq 2
    test "$(grep -c 'ID bigint unsigned not null auto_increment primary key' "$schema_src/plugins/ommysql/createDB.sql")" -eq 2
    grep -F 'SystemEventID bigint unsigned NULL' "$schema_src/plugins/ommysql/createDB.sql" >/dev/null
    (cd "$schema_src" && QUILT_PATCHES=debian/patches quilt pop -a)
    cp "$abs_work/native-schema.patch" "$schema_src/debian/patches/Don-t-create-a-database.patch"
    printf '\n' >>"$schema_src/debian/patches/Don-t-create-a-database.patch"
    if bash "$debian_helper" resolve_patch_policy "$schema_src" \
        "$abs_work/schema-policy/allowed_patch_skips.txt" \
        "$abs_work/schema-policy/allowed_patch_skips.reasons.txt" strict >"$work_dir/schema-drift.out" 2>&1; then
        echo "changed native schema patch was silently refreshed" >&2
        exit 1
    fi
    grep -F 'native Debian patch changed; review refresh' "$work_dir/schema-drift.out" >/dev/null
    cp "$abs_work/native-schema.patch" "$schema_src/debian/patches/Don-t-create-a-database.patch"
    : >"$schema_src/debian/patches/series"
    if bash "$debian_helper" resolve_patch_policy "$schema_src" \
        "$abs_work/schema-policy/allowed_patch_skips.txt" \
        "$abs_work/schema-policy/allowed_patch_skips.reasons.txt" strict >"$work_dir/schema-absent.out" 2>&1; then
        echo "stale native schema refresh was accepted" >&2
        exit 1
    fi
    grep -F 'reviewed Debian patch no longer in series' "$work_dir/schema-absent.out" >/dev/null
fi

spec="$work_dir/rsyslog.spec"
printf '%s\n' '%build' '%configure \' '	--prefix=/usr \' '	--enable-omhttp' >"$spec"
printf '%s\n' '{"disabled_optional_modules": [{"module": "omkinesis", "reason": "fixture"}]}' \
	>"$work_dir/policy.json"
python3 "$disable" "$spec" "$work_dir/policy.json" test
sed -n 3p "$spec" | grep -Fx '	--disable-omkinesis \' >/dev/null
python3 "$disable" "$spec" "$work_dir/policy.json" test
test "$(grep -c -- '--disable-omkinesis' "$spec")" -eq 1
for enabling in '--enable-omkinesis' '--enable-omkinesis=yes' '--enable-omkinesis=optional'; do
	printf '%s\n' '%configure \' "	$enabling" >"$spec"
	if python3 "$disable" "$spec" "$work_dir/policy.json" test 2>/dev/null; then
		echo "native spec enabling a disabled optional module was accepted: $enabling" >&2
		exit 1
	fi
done
# Autoconf treats --enable-MODULE=no as a disable; it is not a conflict.
printf '%s\n' '%configure \' '	--enable-omkinesis=no' >"$spec"
python3 "$disable" "$spec" "$work_dir/policy.json" test

# The daily-stable policies live in .github/, which only a git checkout has.
if [ ! -f "$repo_dir/.github/daily-stable-package-features.yml" ]; then
	echo "daily-stable policies not present (distribution tarball); skipping policy guard checks"
	exit 0
fi
python3 "$guard" "$repo_dir" >/dev/null
fixture="$work_dir/repo"
mkdir -p "$fixture/.github"
cp "$repo_dir"/.github/*-daily-stable*-policy.yml "$repo_dir/.github/daily-stable-package-features.yml" \
	"$fixture/.github/"
{
	cat "$repo_dir/configure.ac"
	printf '%s\n' 'AC_ARG_ENABLE(omfixture,' \
		'        [AS_HELP_STRING([--enable-omfixture],[fixture @<:@default=optional@:>@])],' \
		'        [enable_omfixture="${enableval}"],' \
		'        [enable_omfixture=optional])'
} >"$fixture/configure.ac"
if python3 "$guard" "$fixture" 2>"$work_dir/guard.err"; then
	echo "uncovered auto-enabled module was accepted" >&2
	exit 1
fi
grep -F 'fedora44-daily-stable-policy.yml: add omfixture to disabled_optional_modules' "$work_dir/guard.err" >/dev/null
grep -F 'debian-daily-stable-13-policy.yml: add usr/lib/*/rsyslog/omfixture.so' "$work_dir/guard.err" >/dev/null

# Install-manifest additions for declared packages without a manifest (see
# the head comment).  The CI helper lives in .github/ and needs bash only.
ci_helper="$repo_dir/.github/scripts/debian_package_build.sh"
if [ -f "$ci_helper" ]; then
	manifest_fixture="$work_dir/manifest-fixture"
	mkdir -p "$manifest_fixture"
	printf '%s\n' 'Source: rsyslog' '' 'Package: rsyslog-impcap' 'Architecture: any' >"$manifest_fixture/control"
	printf 'rsyslog-impcap.install\tdebian/tmp/usr/lib/rsyslog/impcap.so\n' >"$work_dir/additions.tsv"
	bash "$ci_helper" apply_install_manifest_additions "$manifest_fixture" "$work_dir/additions.tsv"
	grep -Fx 'debian/tmp/usr/lib/rsyslog/impcap.so' "$manifest_fixture/rsyslog-impcap.install" >/dev/null
	printf 'rsyslog-typo.install\tusr/lib/rsyslog/x.so\n' >"$work_dir/additions.tsv"
	if bash "$ci_helper" apply_install_manifest_additions "$manifest_fixture" "$work_dir/additions.tsv" 2>/dev/null; then
		echo "manifest addition for an undeclared package was accepted" >&2
		exit 1
	fi
	test ! -e "$manifest_fixture/rsyslog-typo.install"
fi

# Debian overlay: bundles, alias names and profile resolution (see the head
# comment).  The fixture mirrors the parts of the native Ubuntu packaging the
# overlay touches.  It uses str.removeprefix(), introduced in Python 3.9.
overlay="$repo_dir/devtools/release/package-feature-overlay.py"
contract="$repo_dir/.github/daily-stable-package-features.yml"
if python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))'; then
	make_deb_fixture() {
		mkdir -p "$1"
		{
			printf '%s\n' 'Source: rsyslog' \
				'Build-Depends: debhelper-compat (= 13),' \
				'               libyaml-dev,' \
				'               libcurl4-openssl-dev,' \
				'               libprotobuf-c-dev,' \
				'               liblognorm-dev,' \
				'               libmaxminddb-dev,' \
				'               libssl-dev,' \
				'               libgnutls28-dev' \
				''
			for package in rsyslog rsyslog-gnutls rsyslog-openssl rsyslog-relp \
				rsyslog-elasticsearch rsyslog-kafka rsyslog-mysql rsyslog-doc "${@:2}"; do
				printf '%s\n' "Package: $package" 'Architecture: any' \
					"Description: fixture $package" ' Fixture.' ''
			done
		} >"$1/control"
		printf '%s\n' 'override_dh_auto_configure:' \
			$'\tdh_auto_configure -- \\' \
			$'\t\t--enable-gnutls \\' \
			$'\t\t--enable-openssl \\' \
			$'\t\t--enable-omstdout \\' \
			$'\t\t--enable-omprog \\' \
			$'\t\t--disable-fmhttp \\' \
			$'\t\t--enable-relp' >"$1/rules"
		printf '%s\n' 'usr/lib/*/rsyslog/imtcp.so' 'usr/lib/*/rsyslog/pm*.so' >"$1/rsyslog.install"
		printf '%s\n' 'usr/lib/*/rsyslog/lmnsd_gtls.so' >"$1/rsyslog-gnutls.install"
		printf '%s\n' 'usr/lib/*/rsyslog/lmnsd_ossl.so' >"$1/rsyslog-openssl.install"
		printf '%s\n' 'usr/lib/*/rsyslog/imrelp.so' 'usr/lib/*/rsyslog/omrelp.so' >"$1/rsyslog-relp.install"
		printf '%s\n' 'usr/lib/*/rsyslog/omelasticsearch.so' >"$1/rsyslog-elasticsearch.install"
		printf '%s\n' 'usr/lib/*/rsyslog/omkafka.so' >"$1/rsyslog-kafka.install"
		printf '%s\n' 'usr/lib/*/rsyslog/ommysql.so' >"$1/rsyslog-mysql.install"
	}
	# "! grep" does not trip errexit, so absence checks go through this.
	refute() {
		if "$@" >/dev/null; then
			echo "unexpected match: $*" >&2
			exit 1
		fi
	}
	# stanza PACKAGE FILE: print one binary package stanza of a control file.
	stanza() {
		awk -v want="Package: $1" 'BEGIN { RS = ""; ORS = "\n" } index($0, want "\n") == 1' "$2"
	}

	deb_native="$work_dir/deb-native"
	make_deb_fixture "$deb_native"
	python3 "$overlay" debian "$deb_native" "$contract" >"$work_dir/deb-native.log"
	# One bundle package for several modules, each module in its manifest.
	test "$(grep -c '^Package: rsyslog-extras$' "$deb_native/control")" -eq 1
	for module in omstdout imbeats mmsnareparse omsendertrack mmaudit mmsnmptrapd fmhttp; do
		grep -Fx "usr/lib/\${DEB_HOST_MULTIARCH}/rsyslog/$module.so" \
			"$deb_native/rsyslog-extras.install" >/dev/null
	done
	grep -Fx 'usr/lib/${DEB_HOST_MULTIARCH}/rsyslog/omkinesis.so' "$deb_native/rsyslog-contrib.install" >/dev/null
	# Former one-module names stay installable and cannot coexist.
	stanza rsyslog-extras "$deb_native/control" >"$work_dir/extras.stanza"
	grep -F 'Provides: rsyslog-omstdout (= ${binary:Version}),' "$work_dir/extras.stanza" >/dev/null
	grep -F 'Conflicts: rsyslog-omstdout,' "$work_dir/extras.stanza" >/dev/null
	grep -F 'Replaces: rsyslog-omstdout,' "$work_dir/extras.stanza" >/dev/null
	# The native disable line is gone, the enable line is there once.
	refute grep -F -- '--disable-fmhttp' "$deb_native/rules"
	test "$(grep -c -- '--enable-fmhttp ' "$deb_native/rules")" -eq 1
	test "$(grep -c -- '--enable-omstdout ' "$deb_native/rules")" -eq 1
	# pm*.so in the native manifest would swallow these; they are not built.
	refute grep -F -e '--enable-pmnull' -e '--enable-pmnormalize' "$deb_native/rules"
	grep -F 'pmnull: rsyslog.install would take it by wildcard, not built' "$work_dir/deb-native.log" >/dev/null
	# libmaxminddb-dev is declared, libpcap-dev is not.
	grep -Fx 'Package: rsyslog-mmdblookup' "$deb_native/control" >/dev/null
	refute grep -Fx 'Package: rsyslog-impcap' "$deb_native/control"
	refute grep -F -- '--enable-impcap' "$deb_native/rules"
	# Profiles name the packages that own their modules, natively or not.
	stanza rsyslog-standard "$deb_native/control" >"$work_dir/standard.stanza"
	for package in rsyslog rsyslog-openssl rsyslog-gnutls rsyslog-omhttp rsyslog-omotel \
		rsyslog-mmnormalize rsyslog-extras rsyslog-relp rsyslog-elasticsearch; do
		grep -F " $package (= \${binary:Version})" "$work_dir/standard.stanza" >/dev/null
	done
	refute grep -F -e rsyslog-contrib -e rsyslog-kafka -e rsyslog-mmdblookup "$work_dir/standard.stanza"
	stanza rsyslog-full "$deb_native/control" >"$work_dir/full.stanza"
	for package in rsyslog-extras rsyslog-contrib rsyslog-kafka rsyslog-mmdblookup rsyslog-omazuredce; do
		grep -F " $package (= \${binary:Version})" "$work_dir/full.stanza" >/dev/null
	done
	# Database packages ask debconf questions: suggested, never pulled in.
	grep -F 'Suggests: rsyslog-mysql' "$work_dir/full.stanza" >/dev/null
	refute grep -F -e 'rsyslog-mysql (=' -e rsyslog-doc -e rsyslog-standard "$work_dir/full.stanza"
	# The module lists drive the published-package smoke test.
	grep -Fx 'debian/rsyslog-standard.modules usr/share/rsyslog/profiles/' \
		"$deb_native/rsyslog-standard.install" >/dev/null
	for module in lmnsd_ossl lmnsd_gtls omhttp omotel mmnormalize imbeats fmhttp imrelp omelasticsearch; do
		grep -Fx "$module" "$deb_native/rsyslog-standard.modules" >/dev/null
	done
	refute grep -Fx -e omkinesis -e mmdblookup -e pmnull "$deb_native/rsyslog-standard.modules"
	grep -Fx omkinesis "$deb_native/rsyslog-full.modules" >/dev/null
	grep -Fx mmdblookup "$deb_native/rsyslog-full.modules" >/dev/null
	# A second run must not change anything.
	cp -r "$deb_native" "$work_dir/deb-native-first"
	python3 "$overlay" debian "$deb_native" "$contract" >/dev/null
	diff -r "$work_dir/deb-native-first" "$deb_native"

	# A baseline that still has a former one-module package keeps that split.
	deb_legacy="$work_dir/deb-legacy"
	make_deb_fixture "$deb_legacy" rsyslog-imbeats
	printf '%s\n' 'usr/lib/*/rsyslog/imbeats.so' >"$deb_legacy/rsyslog-imbeats.install"
	python3 "$overlay" debian "$deb_legacy" "$contract" >/dev/null
	refute grep -F -e 'Package: rsyslog-extras' -e 'Package: rsyslog-contrib' "$deb_legacy/control"
	refute grep -F -- '--enable-mmaudit' "$deb_legacy/rules"
	stanza rsyslog-standard "$deb_legacy/control" | grep -F ' rsyslog-imbeats (= ${binary:Version})' >/dev/null
	grep -Fx imbeats "$deb_legacy/rsyslog-standard.modules" >/dev/null

	# RPM overlay with and without the add-on opt-in (see the head comment).
	rpm_fixture="$work_dir/fixture.spec"
	printf '%s\n' 'Name: rsyslog' \
		'BuildRequires: libyaml-devel' \
		'BuildRequires: libmaxminddb-devel' \
		'BuildRequires: liblognorm-devel' \
		'%description' 'fixture' '' \
		'%package mmaudit' 'Summary: fixture' '%description mmaudit' 'fixture' '' \
		'%if %{with relp}' '%package relp' 'Summary: fixture' '%description relp' 'fixture' '%endif' '' \
		'%package doc' 'Summary: fixture' '%description doc' 'fixture' '' \
		'%prep' '%build' '%configure \' $'\t--enable-omhttp \\' $'\t--enable-relp' '' \
		'%install' 'make install' '' '%define fixture_macro() \' '%post %1 \' 'true \' '%{nil}' '' '%post' 'true' '' \
		'%files' '%{_libdir}/rsyslog/imtcp.so' '%{_libdir}/rsyslog/omstdout.so' '' \
		'%files mmaudit' '%{_libdir}/rsyslog/mmaudit.so' '' \
		'%if %{with relp}' '%files relp' '%{_libdir}/rsyslog/imrelp.so' '%{_libdir}/rsyslog/omrelp.so' '%endif' '' \
		'%files doc' '%doc html' '' \
		'%changelog' >"$rpm_fixture"
	cp "$rpm_fixture" "$work_dir/plain.spec"
	python3 "$overlay" rpm "$work_dir/plain.spec" "$contract" rpm
	refute grep -F -e '%package extras' -e '%package mmdblookup' -e 'profiles' -e '--enable-imbeats' "$work_dir/plain.spec"
	grep -Fx '%package standard' "$work_dir/plain.spec" >/dev/null
	cp "$rpm_fixture" "$work_dir/addons.spec"
	python3 "$overlay" rpm "$work_dir/addons.spec" "$contract" rpm --addons >"$work_dir/addons.log"
	test "$(grep -c '^%package extras$' "$work_dir/addons.spec")" -eq 1
	grep -Fx 'Provides:       rsyslog-imbeats = %version-%release' "$work_dir/addons.spec" >/dev/null
	grep -Fx 'Obsoletes:      rsyslog-imbeats < %version-%release' "$work_dir/addons.spec" >/dev/null
	awk '/^%files extras$/,/^$/' "$work_dir/addons.spec" >"$work_dir/extras.files"
	grep -Fx '%{_libdir}/rsyslog/imbeats.so' "$work_dir/extras.files" >/dev/null
	grep -Fx '%{_libdir}/rsyslog/mmsnareparse.so' "$work_dir/extras.files" >/dev/null
	# Natively packaged modules stay where they are.
	refute grep -F -e omstdout.so -e mmaudit.so "$work_dir/extras.files"
	grep -F 'mmaudit: shipped natively by rsyslog-mmaudit, no add-on package' "$work_dir/addons.log" >/dev/null
	# libmaxminddb-devel is declared, libpcap-devel is not.
	grep -Fx '%package mmdblookup' "$work_dir/addons.spec" >/dev/null
	refute grep -Fx '%package impcap' "$work_dir/addons.spec"
	awk '/^%package full$/,/^%description full$/' "$work_dir/addons.spec" >"$work_dir/full.rpm"
	for package in rsyslog-extras rsyslog-contrib rsyslog-mmaudit rsyslog-mmdblookup rsyslog-omazuredce; do
		grep -Fx "Requires:       $package = %version-%release" "$work_dir/full.rpm" >/dev/null
	done
	# The conditional native package is required under its own condition.
	grep -A2 -Fx '%if %{with relp}' "$work_dir/full.rpm" |
		grep -Fx 'Requires:       rsyslog-relp = %version-%release' >/dev/null
	refute grep -F -e rsyslog-doc -e rsyslog-standard "$work_dir/full.rpm"
	# The module lists are written in %install and owned by the profiles.
	awk '/^%install$/,/^%post$/' "$work_dir/addons.spec" >"$work_dir/install.rpm"
	# A section word inside a macro definition does not end %install: the
	# list is written after the fixture macro, not inside it.
	test "$(grep -n -F 'rsyslog-standard.modules' "$work_dir/install.rpm" | head -n1 | cut -d: -f1)" -gt \
		"$(grep -n -Fx '%{nil}' "$work_dir/install.rpm" | cut -d: -f1)"
	grep -F ">> %{buildroot}%{_datadir}/rsyslog/profiles/rsyslog-standard.modules" "$work_dir/install.rpm" >/dev/null
	# Modules of the conditional package are listed under its condition only.
	grep -A1 -Fx '%if %{with relp}' "$work_dir/install.rpm" | grep -F "printf '%s\n' imrelp omrelp >>" >/dev/null
	test "$(grep -c 'imrelp' "$work_dir/install.rpm")" -eq 2
	awk '/^%files standard$/,/^$/' "$work_dir/addons.spec" |
		grep -Fx '%{_datadir}/rsyslog/profiles/rsyslog-standard.modules' >/dev/null
else
	echo "Skipping feature overlay checks: need Python 3.9+"
fi

# Alpine 3.24 switched to a bare release URL and dropped the autoconf
# dependency. Exercise the same prepare-sources command the APK build uses.
# The feature overlay uses str.removeprefix(), introduced in Python 3.9.
alpine_helper="$repo_dir/devtools/release/alpine-daily-stable.sh"
alpine_policy="$repo_dir/.github/alpine324-daily-stable-policy.yml"
if [ -f "$alpine_helper" ] && [ -f "$alpine_policy" ] &&
	python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))'; then
	alpine_fixture="$work_dir/alpine"
	mkdir -p "$alpine_fixture/baseline" "$alpine_fixture/source/rsyslog-fixture"
	printf '%s\n' "test source" >"$alpine_fixture/source/rsyslog-fixture/README"
	tar -C "$alpine_fixture/source" -czf "$alpine_fixture/dist.tar.gz" rsyslog-fixture
	cat >"$alpine_fixture/baseline/APKBUILD" <<'APKBUILD'
pkgname=rsyslog
pkgver=8.2610.0
pkgrel=1
makedepends="
	curl-dev
	yaml-dev
	"
subpackages="$pkgname-doc"
source="https://github.com/rsyslog/rsyslog/releases/download/v$pkgver/rsyslog-$pkgver.tar.gz
	rsyslog.conf
	"
_plugins="
	omotel
	http:omhttp:fmhttp
	gssapi:imgssapi:omgssapi
	"
build() {
	./configure \
		--enable-omotel \
		--enable-gnutls
}
sha512sums="
fixture  rsyslog-8.2610.0.tar.gz
"
APKBUILD
	bash "$alpine_helper" prepare-sources "$alpine_fixture/baseline" \
		"$alpine_fixture/dist.tar.gz" "$alpine_fixture/prepared" "$alpine_policy" \
		"$repo_dir/.github/daily-stable-package-features.yml" 8.2612.8 1001
	prepared="$alpine_fixture/prepared/APKBUILD"
	grep -Fx 'pkgver=8.2612.8' "$prepared" >/dev/null
	grep -Fx 'pkgrel=1001' "$prepared" >/dev/null
	grep -Fx $'\thttp:omhttp:fmhttp' "$prepared" >/dev/null
	grep -Fx $'\tgssapi:imgssapi:omgssapi:lmnsd_gssapi' "$prepared" >/dev/null
	grep -Fx 'source="$pkgname-$pkgver.tar.gz' "$prepared" >/dev/null
	test "$(grep -c '^[[:blank:]]*autoconf-archive[[:blank:]]*$' "$prepared")" -eq 1
	# Add-on modules on Alpine: a module the baseline lacks gets its own
	# plugin package (no bundles), a module a native plugin package ships
	# stays there, a library module the baseline does not build is left
	# out, and the profiles require the real owning packages and install
	# their module lists.  The oracle is the prepared APKBUILD text.
	grep -Fx $'\timbeats' "$prepared" >/dev/null
	grep -Fx $'\t\t--enable-imbeats \\' "$prepared" >/dev/null
	refute grep -E -e '^[[:blank:]]*(extras|contrib|fmhttp|mmdblookup)$' -e '--enable-fmhttp' "$prepared"
	awk '/^_profile_standard\(\)/,/^}/' "$prepared" >"$alpine_fixture/standard"
	grep -F ' rsyslog-http=$pkgver-r$pkgrel' "$alpine_fixture/standard" >/dev/null
	grep -F ' rsyslog-imbeats=$pkgver-r$pkgrel' "$alpine_fixture/standard" >/dev/null
	refute grep -F -e rsyslog-omhttp= -e rsyslog-mmnormalize= -e rsyslog-relp= "$alpine_fixture/standard"
	grep -F '/usr/share/rsyslog/profiles/rsyslog-standard.modules' "$alpine_fixture/standard" >/dev/null
	awk '/^_profile_full\(\)/,/^}/' "$prepared" | grep -F 'rsyslog-gssapi=$pkgver-r$pkgrel' >/dev/null
	tar -xOf "$alpine_fixture/prepared/rsyslog-8.2612.8.tar.gz" \
		rsyslog-8.2612.8/README | grep -Fx 'test source' >/dev/null
	# An older baseline (Alpine 3.23) has no omotel plugin line and no
	# --enable-omotel option, the anchors used above.  The overlay must
	# then add omotel at the end of _plugins and its option next to the
	# last --enable-* line.  The oracle is the prepared APKBUILD text.
	old_fixture="$work_dir/alpine-old"
	mkdir -p "$old_fixture/baseline"
	sed -e '/^[[:blank:]]*omotel$/d' -e 's/--enable-omotel \\/--enable-imfile \\/' \
		"$alpine_fixture/baseline/APKBUILD" >"$old_fixture/baseline/APKBUILD"
	refute grep -F omotel "$old_fixture/baseline/APKBUILD"
	# Alpine 3.23 also names the GnuTLS driver package rsyslog-tls.  The
	# overlay renames it to the contract name rsyslog-gnutls, which
	# provides and replaces rsyslog-tls so installations upgrade.
	sed -i 's/^\tgssapi:imgssapi:omgssapi$/&\n\ttls:lmnsd_gtls/' "$old_fixture/baseline/APKBUILD"
	cat >>"$old_fixture/baseline/APKBUILD" <<'APKBUILD'
_plugin() {
	local name="${subpkgname#"$pkgname"-}"
	depends="$pkgname=$pkgver-r$pkgrel"
}
APKBUILD
	grep -Fx $'\ttls:lmnsd_gtls' "$old_fixture/baseline/APKBUILD" >/dev/null
	# The 3.23 baseline also carries a backport that the packaged source
	# contains with shifted context: git apply --reverse rejects it, patch(1)
	# reverses it with fuzz and it no longer applies forward, so it must be
	# dropped from source=.  A patch the source does not contain stays.
	# The patch checks need git and patch(1), as on the hosted runners.
	have_patch_tools=false
	if command -v git >/dev/null && command -v patch >/dev/null; then
		have_patch_tools=true
	fi
	mkdir -p "$old_fixture/source/rsyslog-fixture"
	printf '%s\n' one two fixed three four >"$old_fixture/source/rsyslog-fixture/README"
	tar -C "$old_fixture/source" -czf "$old_fixture/dist.tar.gz" rsyslog-fixture
	cat >"$old_fixture/baseline/shifted-backport.patch" <<'PATCH'
--- a/README
+++ b/README
@@ -1,5 +1,5 @@
 one
 two
-broken
+fixed
 three
 old-context
PATCH
	cat >"$old_fixture/baseline/still-needed.patch" <<'PATCH'
--- a/README
+++ b/README
@@ -3,3 +3,3 @@
 fixed
-three
+THREE
 four
PATCH
	if [ "$have_patch_tools" = true ]; then
		sed -i 's/^\trsyslog.conf$/\trsyslog.conf\n\tshifted-backport.patch\n\tstill-needed.patch/' \
			"$old_fixture/baseline/APKBUILD"
		grep -Fx $'\tshifted-backport.patch' "$old_fixture/baseline/APKBUILD" >/dev/null
	else
		echo "Skipping Alpine shifted-patch check: need git and patch"
	fi
	bash "$alpine_helper" prepare-sources "$old_fixture/baseline" \
		"$old_fixture/dist.tar.gz" "$old_fixture/prepared" \
		"$repo_dir/.github/alpine323-daily-stable-policy.yml" \
		"$repo_dir/.github/daily-stable-package-features.yml" 8.2612.8 1001
	old_prepared="$old_fixture/prepared/APKBUILD"
	grep -Fx $'\tomotel' "$old_prepared" >/dev/null
	grep -Fx $'\t\t--enable-omotel \\' "$old_prepared" >/dev/null
	grep -Fx $'\timbeats' "$old_prepared" >/dev/null
	test "$(grep -c '^[[:blank:]]*yaml-dev[[:blank:]]*$' "$old_prepared")" -eq 1
	grep -Fx $'\tgnutls:lmnsd_gtls' "$old_prepared" >/dev/null
	refute grep -Fx $'\ttls:lmnsd_gtls' "$old_prepared"
	grep -Fx $'\tgnutls) provides="$pkgname-tls=$pkgver-r$pkgrel"' "$old_prepared" >/dev/null
	grep -Fx $'\t\treplaces="$pkgname-tls" ;;' "$old_prepared" >/dev/null
	awk '/^_profile_full\(\)/,/^}/' "$old_prepared" | grep -F 'rsyslog-gnutls=$pkgver-r$pkgrel' >/dev/null
	if [ "$have_patch_tools" = true ]; then
		refute grep -F shifted-backport.patch "$old_prepared"
		grep -Fx $'\tstill-needed.patch' "$old_prepared" >/dev/null
	fi
	# A reviewed backport that later upstream work reshaped applies neither
	# forward nor in reverse, so the patch checks would keep it and abuild
	# would fail.  Listed under integrated_baseline_patches with its pinned
	# content and upstream commit, it is dropped when the commit index of
	# the packaged history holds that commit; prepare-sources stops when the
	# commit is missing or reverted, and a patch whose content no longer
	# matches the pin falls back to the patch checks and stays.  The oracle
	# is the prepared source= list and the exit status.
	if [ "$have_patch_tools" = true ]; then
		reviewed_fixture="$work_dir/alpine-reviewed"
		mkdir -p "$reviewed_fixture"
		cp -a "$old_fixture/baseline" "$reviewed_fixture/baseline"
		cat >"$reviewed_fixture/baseline/reshaped-backport.patch" <<'PATCH'
--- a/README
+++ b/README
@@ -1,3 +1,3 @@
 alpha
-beta
+gamma
 delta
PATCH
		sed -i 's/^\tstill-needed.patch$/&\n\treshaped-backport.patch/' \
			"$reviewed_fixture/baseline/APKBUILD"
		reviewed_sha=0123456789abcdef0123456789abcdef01234567
		python3 - "$repo_dir/.github/alpine323-daily-stable-policy.yml" \
			"$reviewed_fixture/policy.yml" "$reviewed_sha" \
			"$(sha256sum "$reviewed_fixture/baseline/reshaped-backport.patch" | cut -d' ' -f1)" <<'PY'
import json
import sys

policy = json.load(open(sys.argv[1], encoding="utf-8"))
policy["integrated_baseline_patches"] = [{
    "name": "reshaped-backport.patch",
    "sha256": sys.argv[4],
    "upstream_commit": sys.argv[3],
    "reason": "fixture backport of an upstream commit",
}]
json.dump(policy, open(sys.argv[2], "w", encoding="utf-8"))
PY
		printf '%s %s\n' "$reviewed_sha" "fixture upstream fix" >"$reviewed_fixture/index-with"
		printf '%s %s\n' 1111111111111111111111111111111111111111 "unrelated" \
			>"$reviewed_fixture/index-without"
		run_reviewed() {
			RSYSLOG_UPSTREAM_COMMIT_INDEX="$1" bash "$alpine_helper" prepare-sources \
				"$reviewed_fixture/baseline" "$old_fixture/dist.tar.gz" \
				"$reviewed_fixture/prepared" "$reviewed_fixture/policy.yml" \
				"$repo_dir/.github/daily-stable-package-features.yml" 8.2612.8 1001
		}
		run_reviewed "$reviewed_fixture/index-with"
		refute grep -F reshaped-backport.patch "$reviewed_fixture/prepared/APKBUILD"
		grep -Fx $'\tstill-needed.patch' "$reviewed_fixture/prepared/APKBUILD" >/dev/null
		refute run_reviewed "$reviewed_fixture/index-without"
		printf '%s %s\n' "$(cut -d' ' -f1 "$reviewed_fixture/index-without")" \
			'Revert "fixture upstream fix"' >>"$reviewed_fixture/index-with"
		refute run_reviewed "$reviewed_fixture/index-with"
		printf '%s\n' ' epsilon' >>"$reviewed_fixture/baseline/reshaped-backport.patch"
		run_reviewed "$reviewed_fixture/index-without"
		grep -Fx $'\treshaped-backport.patch' "$reviewed_fixture/prepared/APKBUILD" >/dev/null
	fi
else
	echo "Skipping Alpine source preparation checks: need the helper, policy and Python 3.9+"
fi
