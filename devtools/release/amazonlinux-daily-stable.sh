#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

usage() {
	cat >&2 <<'EOF'
Usage: amazonlinux-daily-stable.sh <command> [args...]

Commands:
  version
  prepare-sources <baseline-root> <dist-tarball> <output-dir> <policy-file> <feature-contract> <version> <release>
  build-package <prepared-dir> <artifact-dir> <build-log> <expected-evr> <arch>
  sign-rpms <artifact-dir> <fingerprint>
  generate-repo <artifact-dir> <repo-dir> <arch> <fingerprint> <passphrase-file>
  fetch-verified-metadata <public-url> <repo-dir> <expected-fingerprint> <repo-subdir>...
  verify-repo <repo-url> <arch> <expected-evr> <expected-fingerprint>
  manifest <artifact-dir> <expected-evr> <arch> <channel> <distro> <distro-version>
EOF
}

die() {
	echo "ERROR: $*" >&2
	exit 1
}

cmd_version() {
	"$(dirname "${BASH_SOURCE[0]}")/daily-rpm-version.sh" '' '.amzn2023'
}

cmd_prepare_sources() {
	local baseline_root="$1"
	local dist_tarball="$2"
	local output_dir="$3"
	local policy_file="$4"
	local feature_contract="$5"
	local version="$6"
	local release="$7"
	local baseline_spec baseline_sources spec_file tmp_dir source_root

	baseline_spec="$baseline_root/SPECS/rsyslog.spec"
	baseline_sources="$baseline_root/SOURCES"
	[ -f "$baseline_spec" ] || die "missing Amazon Linux spec: $baseline_spec"
	[ -d "$baseline_sources" ] || die "missing Amazon Linux sources: $baseline_sources"
	[ -f "$dist_tarball" ] || die "missing dist tarball: $dist_tarball"
	[ -f "$policy_file" ] || die "missing Amazon Linux policy: $policy_file"
	[ -f "$feature_contract" ] || die "missing package feature contract: $feature_contract"

	rm -rf "$output_dir"
	mkdir -p "$output_dir/SOURCES" "$output_dir/SPECS"
	cp -a "$baseline_sources/." "$output_dir/SOURCES/"
	cp "$baseline_spec" "$output_dir/SPECS/rsyslog.spec"
	spec_file="$output_dir/SPECS/rsyslog.spec"

	tmp_dir="$(mktemp -d)"
	trap 'rm -rf "$tmp_dir"' RETURN
	tar -xzf "$dist_tarball" -C "$tmp_dir"
	source_root="$(find "$tmp_dir" -mindepth 1 -maxdepth 1 -type d -print -quit)"
	[ -n "$source_root" ] || die "dist tarball has no source directory"
	[ "$(find "$tmp_dir" -mindepth 1 -maxdepth 1 -type d | wc -l)" -eq 1 ] ||
		die "dist tarball must contain exactly one source directory"
	# The calendar version already names the dist directory rsyslog-<version>.
	if [ "$source_root" != "$tmp_dir/rsyslog-$version" ]; then
		mv "$source_root" "$tmp_dir/rsyslog-$version"
	fi
	tar -C "$tmp_dir" -czf "$output_dir/SOURCES/rsyslog-$version.tar.gz" \
		"rsyslog-$version"

	python3 "$(dirname "$0")/validate-rpm-baseline-patches.py" \
		"$spec_file" "$policy_file" "Amazon Linux 2023"
	python3 "$(dirname "$0")/rpm-disable-optional-modules.py" \
		"$spec_file" "$policy_file" "Amazon Linux 2023"

	python3 - "$spec_file" "$policy_file" "$version" "$release" <<'PY'
import fnmatch
import json
import pathlib
import re
import sys
from datetime import datetime, timezone

spec_path = pathlib.Path(sys.argv[1])
policy_path = pathlib.Path(sys.argv[2])
version = sys.argv[3]
release = sys.argv[4]
spec = spec_path.read_text(encoding="utf-8")
policy = json.loads(policy_path.read_text(encoding="utf-8"))

manifest_directive = re.compile(r"^%(?!\{)([A-Za-z]+)(?:\([^)]*\))?(?:\s+|$)")
main_files_header = re.compile(r"^%files(?:\s+-f\s+\S+)*\s*$")

def has_manifest_path(path):
    in_main_package = False
    for line in spec.splitlines():
        if main_files_header.match(line):
            in_main_package = True
            continue
        if re.match(r"^%files(?:\s|$)", line):
            in_main_package = False
            continue
        if not in_main_package:
            continue
        manifest_path = line.strip()
        while (match := manifest_directive.match(manifest_path)):
            if match.group(1) == "exclude":
                manifest_path = ""
                break
            manifest_path = manifest_path[match.end():].lstrip()
        if manifest_path == path:
            return True
        if any(character in manifest_path for character in "*?[") and \
                fnmatch.fnmatchcase(path, manifest_path):
            return True
    return False

if not policy.get("drop_stale_html_docs", False):
    raise SystemExit("Amazon Linux policy must explicitly decide about stale HTML docs")

doc_edits = [
    (r"(?m)^Source1:\s*.*\n", "", 1, "Source1"),
    (
        r"(?ms)^%package doc\n.*?(?=^%package elasticsearch\n)",
        "",
        1,
        "doc package",
    ),
    (
        r"(?ms)^%description doc\n.*?(?=^%description elasticsearch\n)",
        "",
        1,
        "doc description",
    ),
    (
        r"(?ms)^# set up rsyslog-doc sources\n.*?^# set up rsyslog sources\n",
        "# set up rsyslog sources\n",
        1,
        "doc prep",
    ),
    (
        r"(?m)^install -d -m 755 %\{buildroot\}%\{rsyslog_docdir\}/html\n",
        "install -d -m 755 %{buildroot}%{rsyslog_docdir}\n",
        1,
        "doc install directory",
    ),
    (
        r"(?m)^# extract documentation\ncp -r doc/\* %\{buildroot\}%\{rsyslog_docdir\}/html\n",
        "",
        1,
        "doc install",
    ),
    (
        r"(?m)^%exclude %\{rsyslog_docdir\}/html\n",
        "",
        1,
        "doc exclusion",
    ),
    (
        r"(?m)^%doc AUTHORS ChangeLog README\.md\n",
        "",
        1,
        "duplicate core docs",
    ),
    (
        r"(?ms)^%files doc\n.*?(?=^%files elasticsearch\n)",
        "",
        1,
        "doc files",
    ),
]
for pattern, replacement, expected, label in doc_edits:
    spec, count = re.subn(pattern, replacement, spec)
    if count != expected:
        raise SystemExit(f"Amazon Linux spec {label} did not match exactly once")

enabled_bconds = policy.get("enabled_bconds", [])
features = [entry.get("feature", "").strip() for entry in enabled_bconds]
if any(not feature for feature in features):
    raise SystemExit("policy contains an empty enabled bcond feature")
if len(features) != len(set(features)):
    raise SystemExit("policy contains duplicate enabled bcond features")
for feature in features:
    spec, count = re.subn(
        rf"(?m)^%bcond_with\s+{re.escape(feature)}\s*$",
        f"%bcond_without {feature}",
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"could not enable Amazon Linux bcond: {feature}")

build_requires = policy.get("supplemental_build_requires", [])
packages = [entry.get("package", "").strip() for entry in build_requires]
if any(not package for package in packages):
    raise SystemExit("policy contains an empty supplemental BuildRequires package")
for package in packages:
    if re.search(rf"(?m)^BuildRequires:\s*{re.escape(package)}(?:\s|$)", spec):
        continue
    spec, count = re.subn(
        r"(?m)^(BuildRequires:\s*autoconf\s*)$",
        rf"\1\nBuildRequires: {package}",
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"could not insert supplemental BuildRequires: {package}")

core_files = policy.get("supplemental_core_files", [])
if any(not path.strip() for path in core_files):
    raise SystemExit("policy contains an empty supplemental core file")
for path in core_files:
    if has_manifest_path(path):
        continue
    spec, count = re.subn(
        r"(?m)^(%\{_libdir\}/rsyslog/lmzlibw\.so\s*)$",
        rf"\1\n{path}",
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"could not add supplemental core file: {path}")

main_files = policy.get("supplemental_main_files", [])
if not isinstance(main_files, list):
    raise SystemExit("supplemental_main_files must be a list")
for entry in main_files:
    if not isinstance(entry, dict):
        raise SystemExit("supplemental main file entry must be an object")
    path = entry.get("path", "").strip()
    anchor = entry.get("anchor", "").strip()
    reason = entry.get("reason", "").strip()
    if not path or not anchor or not reason:
        raise SystemExit("supplemental main file requires path, anchor, and reason")
    if has_manifest_path(path):
        continue
    spec, count = re.subn(
        rf"(?m)^({re.escape(anchor)}\s*)$",
        rf"\1\n{path}",
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"could not add supplemental main file: {path}")

spec, version_count = re.subn(r"(?m)^Version:\s*.*$", f"Version: {version}", spec)
spec, release_count = re.subn(
    r"(?m)^Release:\s*.*$", f"Release: {release}%{{?dist}}", spec
)
spec, source_count = re.subn(
    r"(?m)^Source0:\s*.*$", "Source0: %{name}-%{version}.tar.gz", spec
)
if (version_count, release_count, source_count) != (1, 1, 1):
    raise SystemExit("Amazon Linux spec version/source fields did not match exactly once")

stamp = datetime.now(timezone.utc).strftime("%a %b %d %Y")
entry = (
    f"%changelog\n* {stamp} Adiscon package maintainers "
    f"<release-bot@adiscon.com> - {version}-{release}\n"
    "- Automated rsyslog Amazon Linux 2023 daily stable build.\n\n"
)
spec, changelog_count = re.subn(r"(?m)^%changelog\s*$", entry.rstrip(), spec, count=1)
if changelog_count != 1:
    raise SystemExit("Amazon Linux spec has no unique %changelog marker")

spec_path.write_text(spec, encoding="utf-8")
PY

	# A target opts in to the bundles, optional add-on packages and resolved
	# profiles with "addon_packages": true in its policy, once its
	# publication checks no longer expect the fixed profile lists.
	local addon_args=()
	if python3 -c 'import json, sys; sys.exit(json.load(open(sys.argv[1])).get("addon_packages") is not True)' \
		"$policy_file"; then
		addon_args=(--addons)
	fi
	python3 "$(dirname "$0")/package-feature-overlay.py" rpm \
		"$spec_file" "$feature_contract" rpm "${addon_args[@]}"
	# Require at least the library builds that rsyslog is built against.
	python3 "$(dirname "$0")/own-library-requires.py" "$spec_file"

	rm -rf "$tmp_dir"
	trap - RETURN
}

# builddep keeps an already installed library (the image may ship the
# distribution's libestr), and a -devel package then follows that version.
# With the project library repository configured, move every installed
# library package to its newest version, which is ours (release 100.<n>),
# and show what the build uses.
upgrade_own_libraries() {
	local packages
	[ -e /etc/yum.repos.d/rsyslog-libs.repo ] || return 0
	packages="$(rpm -qa --qf '%{NAME}\n' |
		grep -E '^lib(estr|fastjson|lognorm|relp|logging)(-devel|-utils)?$' || true)"
	[ -n "$packages" ] || return 0
	# shellcheck disable=SC2086 # one package name per word
	dnf -q -y upgrade $packages
	# shellcheck disable=SC2086
	rpm -q $packages
}

cmd_build_package() {
	local prepared_dir="$1"
	local artifact_dir="$2"
	local build_log="$3"
	local expected_evr="$4"
	local arch="$5"
	local build_root srpm rpm_file actual_evr rc

	command -v dnf >/dev/null || die "dnf is not installed"
	command -v rpmbuild >/dev/null || die "rpmbuild is not installed"
	rm -rf "$artifact_dir"
	mkdir -p "$artifact_dir/srpm" "$artifact_dir/rpms"

	dnf -q -y builddep "$prepared_dir/SPECS/rsyslog.spec"
	upgrade_own_libraries
	set +e
	rpmbuild -bs --define "_topdir $prepared_dir" \
		"$prepared_dir/SPECS/rsyslog.spec" 2>&1 | tee "$build_log"
	rc=${PIPESTATUS[0]}
	set -e
	[ "$rc" -eq 0 ] || return "$rc"

	srpm="$(find "$prepared_dir/SRPMS" -maxdepth 1 -type f -name '*.src.rpm' -print -quit)"
	[ -n "$srpm" ] || die "rpmbuild did not produce a source RPM"
	cp "$srpm" "$artifact_dir/srpm/"

	build_root="$(mktemp -d)"
	trap 'rm -rf "$build_root"' RETURN
	mkdir -p "$build_root/BUILD" "$build_root/BUILDROOT" "$build_root/RPMS" \
		"$build_root/SOURCES" "$build_root/SPECS" "$build_root/SRPMS"
	set +e
	rpmbuild --rebuild --define "_topdir $build_root" "$srpm" \
		2>&1 | tee -a "$build_log"
	rc=${PIPESTATUS[0]}
	set -e
	[ "$rc" -eq 0 ] || return "$rc"

	find "$build_root/RPMS" -type f -name '*.rpm' -exec cp -a {} "$artifact_dir/rpms/" \;
	rpm_file="$(find "$artifact_dir/rpms" -maxdepth 1 -type f \
		-name 'rsyslog-[0-9]*.rpm' ! -name '*-debuginfo-*' ! -name '*-debugsource-*' \
		-print -quit)"
	[ -n "$rpm_file" ] || die "rpmbuild did not produce the base rsyslog RPM"
	[ "$(rpm -qp --qf '%{ARCH}\n' "$rpm_file")" = "$arch" ] ||
		die "base RPM architecture does not match $arch"
	actual_evr="$(rpm -qp --qf '%{VERSION}-%{RELEASE}\n' "$rpm_file")"
	[ "$actual_evr" = "$expected_evr" ] ||
		die "built RPM EVR $actual_evr does not match $expected_evr"
	local package
	for package in openssl gnutls omhttp omotel omazuredce standard full; do
		find "$artifact_dir/rpms" -maxdepth 1 -type f \
			-name "rsyslog-${package}-[0-9]*.rpm" -print -quit | grep -q . ||
			die "rsyslog-$package RPM was not produced"
	done

	cp "$build_log" "$artifact_dir/build.log"
	cp "$prepared_dir/SPECS/rsyslog.spec" "$artifact_dir/rsyslog.spec"
	rm -rf "$build_root"
	trap - RETURN
}

command="${1:-}"
case "$command" in
	version)
		shift
		cmd_version "$@"
		;;
	prepare-sources)
		shift
		cmd_prepare_sources "$@"
		;;
	build-package)
		shift
		cmd_build_package "$@"
		;;
	sign-rpms | generate-repo | fetch-verified-metadata | import-packages | verify-repo | manifest)
		exec "$(dirname "$0")/rpm-daily-stable.sh" "$@"
		;;
	*)
		usage
		exit 2
		;;
esac
