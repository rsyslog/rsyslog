#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

usage() {
	cat >&2 <<'EOF'
Usage: alpine-daily-stable.sh <command> [args...]

Commands:
  version
  prepare-sources <baseline-dir> <dist-tarball> <output-dir> <policy-file> <feature-contract> <pkgver> [pkgrel]
  verify-artifacts <artifact-dir> <expected-version> <arch>
  verify-published <repo-url> <arch> <expected-version> <public-key-sha256>
  generate-index <artifact-dir> <previous-index> <repo-dir> <arch> <private-key> <public-key>
  manifest <artifact-dir> <expected-version> <arch> <channel> <distro> <distro-version>

Environment:
  ALPINE_INDEX_DESCRIPTION  generate-index: index description
                            (default "rsyslog Alpine daily stable")
EOF
}

die() {
	echo "ERROR: $*" >&2
	exit 1
}

base_version() {
	local configure_file script_dir

	script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
	configure_file="${RSYSLOG_SOURCE_DIR:-$script_dir/../..}/configure.ac"
	sed -n 's/AC_INIT(\[rsyslog\],\[\([^]]*\)\].*/\1/p' "$configure_file" |
		sed 's/\.daily$//'
}

cmd_version() {
	local base date run attempt serial pkgver expected_version

	base="$(base_version)"
	[ -n "$base" ] || die "could not determine base version"
	date="${RSYSLOG_BUILD_DATE:-$(date -u +%Y%m%d)}"
	printf '%s\n' "$date" | grep -Eq '^[0-9]{8}$' ||
		die "RSYSLOG_BUILD_DATE must use YYYYMMDD"
	run="${GITHUB_RUN_NUMBER:-0}"
	attempt="${GITHUB_RUN_ATTEMPT:-1}"
	printf '%s\n' "$run" | grep -Eq '^[0-9]+$' ||
		die "GITHUB_RUN_NUMBER must be numeric"
	printf '%s\n' "$attempt" | grep -Eq '^[0-9]+$' ||
		die "GITHUB_RUN_ATTEMPT must be numeric"
	[ "$attempt" -le 99 ] || die "GITHUB_RUN_ATTEMPT exceeds two digits"
	# Keep the serial well below 2^63: newer apk-tools reject longer numeric
	# version components ("is not a valid version").
	[ "$run" -le 99999 ] || die "GITHUB_RUN_NUMBER exceeds five digits"
	serial="$(printf '%s%05d%02d' "$date" "$run" "$attempt")"
	pkgver="${base}_p${serial}"
	expected_version="${pkgver}-r0"

	printf '%s\n' "$expected_version"
	if [ -n "${GITHUB_OUTPUT:-}" ]; then
		{
			printf 'pkgver=%s\n' "$pkgver"
			printf 'expected_version=%s\n' "$expected_version"
			printf 'archive_date=%s-%s-%s\n' \
				"${date:0:4}" "${date:4:2}" "${date:6:2}"
		} >> "$GITHUB_OUTPUT"
	fi
}

cmd_prepare_sources() {
	local baseline_dir="$1"
	local dist_tarball="$2"
	local output_dir="$3"
	local policy_file="$4"
	local feature_contract="$5"
	local pkgver="$6"
	local pkgrel="${7:-0}"
	[[ "$pkgrel" =~ ^(0|[1-9][0-9]*)$ ]] || die "pkgrel must be numeric"
	local tmp_dir source_root

	[ -f "$baseline_dir/APKBUILD" ] ||
		die "missing Alpine packaging baseline: $baseline_dir/APKBUILD"
	[ -f "$dist_tarball" ] || die "missing dist tarball: $dist_tarball"
	[ -f "$policy_file" ] || die "missing Alpine packaging policy: $policy_file"
	[ -f "$feature_contract" ] || die "missing package feature contract: $feature_contract"

	rm -rf "$output_dir"
	mkdir -p "$output_dir"
	find "$baseline_dir" -maxdepth 1 -type f -exec cp -a {} "$output_dir/" \;

	tmp_dir="$(mktemp -d)"
	trap 'rm -rf "$tmp_dir"' RETURN
	tar -xzf "$dist_tarball" -C "$tmp_dir"
	source_root="$(find "$tmp_dir" -mindepth 1 -maxdepth 1 -type d -print -quit)"
	[ -n "$source_root" ] || die "dist tarball has no source directory"
	[ "$(find "$tmp_dir" -mindepth 1 -maxdepth 1 -type d | wc -l)" -eq 1 ] ||
		die "dist tarball must contain exactly one source directory"
	if [ "$source_root" != "$tmp_dir/rsyslog-$pkgver" ]; then
		mv "$source_root" "$tmp_dir/rsyslog-$pkgver"
	fi
	tar -C "$tmp_dir" -czf "$output_dir/rsyslog-$pkgver.tar.gz" \
		"rsyslog-$pkgver"

	python3 - "$output_dir/APKBUILD" "$policy_file" "$pkgver" "$tmp_dir/rsyslog-$pkgver" "$pkgrel" \
		"$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)" <<'PY'
import hashlib
import json
import os
import pathlib
import re
import subprocess
import sys

sys.path.insert(0, sys.argv[6])
import upstream_patch_detect  # noqa: E402

path = pathlib.Path(sys.argv[1])
policy = json.loads(pathlib.Path(sys.argv[2]).read_text(encoding="utf-8"))
pkgver = sys.argv[3]
pkgrel = sys.argv[5]
text = path.read_text(encoding="utf-8")

MAKEDEPENDS_RE = re.compile(
    r"(?ms)(?P<head>^makedepends=(?P<quote>[\"']))(?P<body>.*?)(?P=quote)"
)


def add_makedepends(text, package):
    """Add package to the APKBUILD makedepends assignment (no-op if present).

    Supports both multi-line (one dependency per line, tab or space
    indented) and single-line (space separated) assignments, independent
    of which other dependencies the assignment lists.
    """
    match = MAKEDEPENDS_RE.search(text)
    if not match:
        raise SystemExit("could not find makedepends assignment in APKBUILD")
    body = match.group("body")
    if package in body.split():
        return text
    stripped = body.rstrip()
    trailing = body[len(stripped):]
    if "\n" in body:
        indent = "\t"
        for line in stripped.split("\n")[1:]:
            if line.strip():
                indent = line[: len(line) - len(line.lstrip())]
                break
        body = f"{stripped}\n{indent}{package}{trailing}"
    else:
        body = f"{stripped} {package}{trailing}" if stripped else package
    return text[: match.start("body")] + body + text[match.end("body"):]


for plugin, modules in policy.get("supplemental_plugin_modules", {}).items():
    pattern = rf"(?m)^(\s*{re.escape(plugin)}):([a-z0-9_:]+)$"

    def extend_plugin(match):
        existing = match[2].split(":")
        return f"{match[1]}:{':'.join(existing + [m for m in modules if m not in existing])}"

    text, count = re.subn(pattern, extend_plugin, text)
    if count != 1:
        raise SystemExit(f"expected exactly one native module group for {plugin}")

for entry in policy.get("supplemental_makedepends", []):
    package = entry.get("package", "").strip()
    if not package:
        raise SystemExit("policy contains an empty supplemental makedepends package")
    text = add_makedepends(text, package)

# A native backport that later upstream work reshaped no longer reverses
# cleanly, so the patch checks below would keep it and abuild would fail.
# integrated_baseline_patches lists such reviewed backports: name, pinned
# sha256, the upstream commits that make up the fix, and a reason.  A
# listed patch is dropped only while its content still matches the pin and
# every listed commit is in the packaged history (RSYSLOG_UPSTREAM_COMMIT_INDEX,
# a "git log --format='%H %s'" of the source) and not reverted.  A patch
# whose content changed falls back to the checks below.
integrated = {}
for entry in policy.get("integrated_baseline_patches", []):
    name = entry.get("name", "").strip() if isinstance(entry, dict) else ""
    if not re.fullmatch(r"[a-zA-Z0-9._+-]+[.]patch", name):
        raise SystemExit("integrated Alpine baseline patch has an invalid name")
    digest = entry.get("sha256", "").lower()
    if not re.fullmatch(r"[0-9a-f]{64}", digest):
        raise SystemExit(f"integrated Alpine baseline patch {name} has an invalid SHA-256")
    if not entry.get("reason", "").strip():
        raise SystemExit(f"integrated Alpine baseline patch {name} has no reason")
    commits = entry.get("required_upstream_commits", [])
    if not isinstance(commits, list):
        raise SystemExit(f"integrated Alpine baseline patch {name} has invalid upstream commits")
    if "upstream_commit" in entry:
        commits = [entry["upstream_commit"], *commits]
    if not commits or any(not isinstance(sha, str) or not re.fullmatch(r"[0-9a-f]{40}", sha)
                          for sha in commits):
        raise SystemExit(f"integrated Alpine baseline patch {name} has invalid upstream commits")
    if name in integrated:
        raise SystemExit(f"integrated Alpine baseline patch {name} is listed more than once")
    integrated[name] = (digest, commits)
index_path = os.environ.get("RSYSLOG_UPSTREAM_COMMIT_INDEX", "")
commit_index = upstream_patch_detect.load_commit_index(index_path) if index_path else None


def reviewed_integrated(token, patch):
    if token not in integrated:
        return False
    digest, commits = integrated[token]
    if hashlib.sha256(patch.read_bytes()).hexdigest() != digest:
        print(f"::warning title=Alpine reviewed patch changed::{token} differs from its "
              "reviewed content; checking it against the packaged source instead", flush=True)
        return False
    if commit_index is None:
        raise SystemExit(f"reviewed Alpine patch {token} needs RSYSLOG_UPSTREAM_COMMIT_INDEX")
    for sha in commits:
        if sha not in commit_index[0]:
            raise SystemExit(f"reviewed Alpine patch {token} requires upstream commit {sha} "
                             "in the packaged history")
        if upstream_patch_detect.is_reverted(commit_index[0][sha], commit_index[1]):
            raise SystemExit(f"reviewed Alpine patch {token} requires reverted upstream commit {sha}")
    return True


# Otherwise omit only a native patch whose reverse applies cleanly to the
# exact source tarball being packaged. Keep patches still needed by that source.
source_dir = pathlib.Path(sys.argv[4])
source_assignment = re.search(r'(?ms)^source="(?P<body>[^"]*)"', text)
if not source_assignment:
    raise SystemExit("could not find native Alpine source assignment")
source_lines = source_assignment["body"].splitlines(keepends=True)
kept = []
declared = set()
for line in source_lines:
    token = line.strip()
    if not re.fullmatch(r"[a-zA-Z0-9._+-]+[.]patch", token):
        kept.append(line)
        continue
    patch = path.parent / token
    if not patch.is_file():
        raise SystemExit(f"missing declared native Alpine patch: {token}")
    declared.add(token)
    if reviewed_integrated(token, patch):
        print(f"Alpine patch integrated upstream (reviewed): {token}")
        continue
    checked = subprocess.run(
        ["git", "apply", "--reverse", "--check", str(patch.resolve())],
        cwd=source_dir, capture_output=True, check=False,
    )
    if checked.returncode == 0:
        print(f"Alpine patch already in packaged source: {token}")
        continue
    # git apply wants exact context.  A backport made for an older release
    # can sit in the source with shifted context; treat it as applied only
    # when it no longer applies forward and its reverse applies with the
    # usual patch(1) fuzz, which is what abuild's patch step would detect.
    def patch_dry_run(*extra):
        return subprocess.run(
            ["patch", "-p1", "--dry-run", "--batch", "--force", "-s", *extra,
             "-i", str(patch.resolve())],
            cwd=source_dir, capture_output=True, check=False,
        ).returncode == 0
    if not patch_dry_run() and patch_dry_run("-R"):
        print(f"Alpine patch already in packaged source (shifted context): {token}")
    else:
        kept.append(line)
text = text[:source_assignment.start("body")] + "".join(kept) + text[source_assignment.end("body"):]
stale = sorted(set(integrated) - declared)
if stale:
    print("::warning title=Alpine stale patch policy::reviewed patches absent from the "
          "baseline can be dropped from the policy: " + ", ".join(stale), flush=True)

text, version_count = re.subn(r"(?m)^pkgver=.*$", f"pkgver={pkgver}", text)
text, release_count = re.subn(r"(?m)^pkgrel=.*$", f"pkgrel={pkgrel}", text)
text, source_count = re.subn(
    # Older baselines name the file ("$pkgname-$pkgver.tar.gz::URL"); newer
    # ones list the bare release URL as the first source entry. Leave any
    # closing quote in place when the assignment ends on the same line.
    r'(?m)^source="(?:\$pkgname-\$pkgver\.tar\.gz::[^"\n]+|https?://[^\s"]+/rsyslog-\$pkgver\.tar\.gz)(?="?$)',
    'source="$pkgname-$pkgver.tar.gz',
    text,
)
if (version_count, release_count, source_count) != (1, 1, 1):
    raise SystemExit("Alpine APKBUILD version/source fields did not match exactly once")

# abuild checksum recreates this block from the prepared local source files.
text, checksum_count = re.subn(r'(?ms)^sha512sums=".*?"\s*$', "", text)
if checksum_count != 1:
    raise SystemExit("Alpine APKBUILD has no unique sha512sums block")
path.write_text(text.rstrip() + "\n", encoding="utf-8")
PY

	python3 "$(dirname "$0")/package-feature-overlay.py" alpine \
		"$output_dir/APKBUILD" "$feature_contract"

	rm -rf "$tmp_dir"
	trap - RETURN
}

cmd_verify_artifacts() {
	local artifact_dir="$1"
	local expected_version="$2"
	local arch="$3"
	local base_apk

	base_apk="$(find "$artifact_dir" -maxdepth 1 -type f \
		-name "rsyslog-${expected_version}.apk" -print -quit)"
	[ -n "$base_apk" ] ||
		die "base rsyslog APK for $expected_version is absent"
	local package
	for package in openssl gnutls http omotel omazuredce gssapi standard full; do
		[ -f "$artifact_dir/rsyslog-$package-$expected_version.apk" ] ||
			die "rsyslog-$package APK for $expected_version is absent"
	done
	apk --keys-dir /etc/apk/keys verify "$artifact_dir/"*.apk ||
		die "one or more rsyslog APKs failed signature or integrity verification"
	find "$artifact_dir" -maxdepth 1 -type f -name '*.apk' -print -quit |
		grep -q . || die "no APK artifacts were produced"
	[ "$(apk --print-arch)" = "$arch" ] ||
		die "builder architecture $(apk --print-arch) does not match $arch"
}

cmd_verify_published() {
	local repo_url="$1"
	local arch="$2"
	local expected_version="$3"
	local expected_public_key_sha256="$4"
	local attempt installed_version module_version verification_rc=1

	[ -n "$repo_url" ] || die "missing public Alpine repository URL"
	curl -fsSL "$repo_url/rsyslog-alpine-archive.rsa.pub" \
		-o /tmp/rsyslog-alpine-cdn-key.pub
	[ "$(sha256sum /tmp/rsyslog-alpine-cdn-key.pub | awk '{print $1}')" = \
		"$expected_public_key_sha256" ] || die "CDN public key digest mismatch"
	curl -fsSL "$repo_url/$arch/APKINDEX.tar.gz" \
		-o /tmp/rsyslog-alpine-cdn-index.tar.gz
	tar -tzf /tmp/rsyslog-alpine-cdn-index.tar.gz | grep -Fxq APKINDEX ||
		die "CDN repository index is invalid"

	for attempt in $(seq 1 20); do
		rm -f /tmp/rsyslog-alpine-archive.rsa.pub
		if curl -fsSL "$repo_url/rsyslog-alpine-archive.rsa.pub" \
			-o /tmp/rsyslog-alpine-archive.rsa.pub &&
			[ "$(sha256sum /tmp/rsyslog-alpine-archive.rsa.pub | awk '{print $1}')" = \
				"$expected_public_key_sha256" ]; then
			cp /tmp/rsyslog-alpine-archive.rsa.pub /etc/apk/keys/
			if ! grep -Fxq "$repo_url" /etc/apk/repositories; then
				echo "$repo_url" >> /etc/apk/repositories
			fi
			if apk update --no-cache &&
				apk add --no-cache \
					"rsyslog=$expected_version" \
					"rsyslog-standard=$expected_version" \
					"rsyslog-http=$expected_version" \
					"rsyslog-gssapi=$expected_version"; then
				verification_rc=0
				break
			fi
		fi
		echo "Published repository not ready yet, retrying ($attempt/20)..."
		[ "$attempt" -eq 20 ] || sleep 30
	done
	[ "$verification_rc" -eq 0 ] || die "could not install the expected published packages"
	installed_version="$(
		apk query --from installed --fields version --format json rsyslog |
			sed -n 's/.*"version": "\([^"]*\)".*/\1/p'
	)"
	[ "$installed_version" = "$expected_version" ] || die "installed rsyslog version mismatch"
	local package module_file
	for package in openssl gnutls http omotel gssapi standard; do
		module_version="$(
			apk query --from installed --fields version --format json "rsyslog-$package" |
				sed -n 's/.*"version": "\([^"]*\)".*/\1/p'
		)"
		[ "$module_version" = "$expected_version" ] ||
			die "installed rsyslog-$package version mismatch"
	done
	apk add --no-cache "rsyslog-full=$expected_version" ||
		die "could not install the expected full profile package"
	# rsyslog-full depends on every plugin package this target builds, so
	# the exact set follows the APKBUILD.  Each rsyslog dependency must be
	# locked to this build, and the core set must be present.
	full_dependencies="$(apk info -R --from installed rsyslog-full)"
	actual_full_dependencies="$(
		printf '%s\n' "$full_dependencies" | sed '1d' | grep '^rsyslog' | sort
	)"
	if printf '%s\n' "$actual_full_dependencies" | grep -Fv "=$expected_version"; then
		die "rsyslog-full has dependencies that are not locked to $expected_version"
	fi
	for package in rsyslog rsyslog-openssl rsyslog-gnutls rsyslog-omotel rsyslog-omazuredce; do
		printf '%s\n' "$actual_full_dependencies" | grep -Fxq "$package=$expected_version" ||
			die "rsyslog-full does not depend on $package=$expected_version"
	done
	# Every module a profile lists must be installed with it.
	local profile module
	for profile in rsyslog-standard rsyslog-full; do
		[ -s "/usr/share/rsyslog/profiles/$profile.modules" ] ||
			die "$profile does not install its module list"
		while IFS= read -r module; do
			[ -f "/usr/lib/rsyslog/$module.so" ] ||
				die "$profile lists $module, but no installed package ships it"
		done < "/usr/share/rsyslog/profiles/$profile.modules"
	done
	for package in omazuredce full; do
		module_version="$(
			apk query --from installed --fields version --format json "rsyslog-$package" |
				sed -n 's/.*"version": "\([^"]*\)".*/\1/p'
		)"
		[ "$module_version" = "$expected_version" ] ||
			die "installed rsyslog-$package version mismatch"
	done
	# OWN_LIBRARIES lists the packages of our own libraries the build used
	# ("name=version", space separated).  The publication carries them, so
	# what rsyslog pulls in must be exactly those, not Alpine's copies.
	if [ -n "${OWN_LIBRARIES:-}" ]; then
		local pin library library_version
		for library in libestr libfastjson; do
			case " $OWN_LIBRARIES " in
				*" $library="*) ;;
				*) die "OWN_LIBRARIES does not list $library" ;;
			esac
		done
		for pin in $OWN_LIBRARIES; do
			library="${pin%%=*}"
			library_version="$(
				apk query --from installed --fields version --format json "$library" 2>/dev/null |
					sed -n 's/.*"version": "\([^"]*\)".*/\1/p'
			)" || library_version=
			case "$library" in
				libestr | libfastjson)
					[ -n "$library_version" ] || die "$library is not installed"
					;;
			esac
			[ -z "$library_version" ] || [ "$library_version" = "${pin#*=}" ] ||
				die "installed $library $library_version is not our ${pin#*=}"
		done
		echo "rsyslog uses our own libraries: $OWN_LIBRARIES"
	fi
	for package in openssl gnutls http omotel omazuredce gssapi; do
		case "$package" in
			openssl) module_file=lmnsd_ossl.so ;;
			gnutls) module_file=lmnsd_gtls.so ;;
			gssapi) module_file=lmnsd_gssapi.so ;;
			http) module_file=omhttp.so ;;
			*) module_file=$package.so ;;
		esac
		module_file="${module_file//./\\.}"
		apk info -L "rsyslog-$package" | grep -Eq "/rsyslog/$module_file$" ||
			die "$package module file is absent"
	done
	apk info -L rsyslog-http | grep -Eq '/rsyslog/fmhttp[.]so$' ||
		die "rsyslog-http is missing fmhttp.so"
	rsyslogd -v | sed -n '1p' | grep -F "${expected_version%-r*}" ||
		die "rsyslogd does not report the calendar package version"
	"$(dirname "$0")/package-feature-smoke.sh"
}

cmd_generate_index() {
	local artifact_dir="$1"
	local previous_index="$2"
	local repo_dir="$3"
	local arch="$4"
	local private_key="$5"
	local public_key="$6"
	local index_path keys_dir

	[ -f "$private_key" ] || die "missing Alpine repository private key"
	[ -f "$public_key" ] || die "missing Alpine repository public key"
	mkdir -p "$repo_dir/$arch"
	cp -a "$artifact_dir"/*.apk "$repo_dir/$arch/"
	index_path="$repo_dir/$arch/APKINDEX.tar.gz"
	keys_dir="$(mktemp -d)"
	trap 'rm -rf "$keys_dir"' RETURN
	cp "$public_key" "$keys_dir/$(basename "$public_key")"
	if [ -s "$previous_index" ]; then
		apk --keys-dir "$keys_dir" index --merge --index "$previous_index" \
			--no-warnings \
			--description "${ALPINE_INDEX_DESCRIPTION:-rsyslog Alpine daily stable}" \
			--output "$index_path" "$repo_dir/$arch"/*.apk
	else
		apk --keys-dir "$keys_dir" index \
			--no-warnings \
			--description "${ALPINE_INDEX_DESCRIPTION:-rsyslog Alpine daily stable}" \
			--output "$index_path" "$repo_dir/$arch"/*.apk
	fi
	# Drop expired daily versions before signing (only when the workflow
	# sets ARCHIVE_RETENTION=daily-stable); the host GC deletes the files.
	python3 "$(dirname "${BASH_SOURCE[0]}")/daily-retention.py" \
		filter-apkindex "$index_path"
	abuild-sign --type RSA256 --private "$private_key" \
		--public "$(basename "$public_key")" "$index_path"
	cp "$public_key" "$repo_dir/$(basename "$public_key")"
	rm -rf "$keys_dir"
	trap - RETURN
}

cmd_manifest() {
	local artifact_dir="$1"
	local expected_version="$2"
	local arch="$3"
	local channel="$4"
	local distro="$5"
	local distro_version="$6"

	python3 - "$artifact_dir" "$expected_version" "$arch" "$channel" \
		"$distro" "$distro_version" <<'PY'
import hashlib
import json
import os
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
manifest = {
    "version": sys.argv[2],
    "architecture": sys.argv[3],
    "channel": sys.argv[4],
    "distribution": sys.argv[5],
    "distribution_version": sys.argv[6],
    "packaging_baseline": os.environ.get("BASELINE_SHA", ""),
    "source_commit": os.environ.get("SOURCE_GIT_SHA", ""),
    "files": [],
}
for path in sorted(root.rglob("*")):
    if not path.is_file() or path.name in {"manifest.json", "SHA256SUMS"}:
        continue
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    manifest["files"].append(
        {"path": str(path.relative_to(root)), "sha256": digest, "size": path.stat().st_size}
    )
(root / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
with (root / "SHA256SUMS").open("w", encoding="utf-8") as output:
    for entry in manifest["files"]:
        output.write(f"{entry['sha256']}  {entry['path']}\n")
PY
}

command="${1:-}"
case "$command" in
	version) shift; cmd_version "$@" ;;
	prepare-sources) shift; cmd_prepare_sources "$@" ;;
	verify-artifacts) shift; cmd_verify_artifacts "$@" ;;
	verify-published) shift; cmd_verify_published "$@" ;;
	generate-index) shift; cmd_generate_index "$@" ;;
	manifest) shift; cmd_manifest "$@" ;;
	*) usage; exit 2 ;;
esac
