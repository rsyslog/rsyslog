#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

usage() {
  cat >&2 <<'EOF'
Usage: rpm-daily-stable.sh <command> [args...]

Commands:
  version
  fetch-git-baseline <policy-file> <output-dir>
  prepare-sources <baseline-dir> <dist-tarball> <output-dir> <policy-file> <feature-contract> <version> <release>
  build-package <prepared-dir> <mock-config> <artifact-dir> <build-log> <expected-evr> <arch>
  sign-rpms <artifact-dir> <fingerprint>
  generate-repo <artifact-dir> <repo-dir> <arch> <fingerprint> <passphrase-file>
  fetch-verified-metadata <public-url> <repo-dir> <expected-fingerprint> <repo-subdir>...
  import-packages <source-url> <expected-fingerprint> <repo-dir> <repo-subdir> <dest-dir>
  verify-repo <repo-url> <arch> <expected-evr> <expected-fingerprint>
  manifest <artifact-dir> <expected-evr> <arch> <channel> <distro> <distro-version>

Environment:
  ARCHIVE_ALLOW_EMPTY_INDEX  fetch-verified-metadata: when "true", a repomd.xml
                             answered with HTTP 404 starts that repository
                             from scratch even though
                             <public-url>/publication-status.json shows the
                             prefix was published before (manual recovery,
                             e.g. a newly added arch); never set it in
                             workflows
EOF
}

die() {
  echo "ERROR: $*" >&2
  exit 1
}

log_warning() {
  if [ "${GITHUB_ACTIONS:-}" = true ]; then
    echo "::warning::$*"
  else
    echo "WARNING: $*" >&2
  fi
}

base_version() {
  local configure_file script_dir

  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  configure_file="${RSYSLOG_SOURCE_DIR:-$script_dir/../..}/configure.ac"
  sed -n 's/AC_INIT(\[rsyslog\],\[\([^]]*\)\].*/\1/p' "$configure_file" |
    sed 's/\.daily$//'
}

short_commit_sha() {
  local candidate="${SOURCE_GIT_SHA:-${GITHUB_SHA:-}}"

  if [ -n "$candidate" ] &&
     printf '%s\n' "$candidate" | grep -Eq '^[0-9a-fA-F]{12,64}$'; then
    printf '%.12s\n' "$candidate" | tr '[:upper:]' '[:lower:]'
    return
  fi

  git rev-parse --verify HEAD >/dev/null 2>&1 ||
    die "could not determine git commit"
  git rev-parse --short=12 HEAD
}

cmd_version() {
  local version date run attempt short_sha release expected_evr

  version="$(base_version)"
  [ -n "$version" ] || die "could not determine base version"
  date="${RSYSLOG_BUILD_DATE:-$(date -u +%Y%m%d)}"
  printf '%s\n' "$date" | grep -Eq '^[0-9]{8}$' ||
    die "RSYSLOG_BUILD_DATE must use YYYYMMDD"
  run="${GITHUB_RUN_NUMBER:-0}"
  attempt="${GITHUB_RUN_ATTEMPT:-1}"
  short_sha="$(short_commit_sha)"
  release="0.daily${date}.${run}.${attempt}.git${short_sha}.adiscon1"
  expected_evr="${version}-${release}.el10"

  printf '%s\n' "$expected_evr"
  if [ -n "${GITHUB_OUTPUT:-}" ]; then
    {
      printf 'version=%s\n' "$version"
      printf 'release=%s\n' "$release"
      printf 'expected_evr=%s\n' "$expected_evr"
      printf 'archive_date=%s-%s-%s\n' \
        "${date:0:4}" "${date:4:2}" "${date:6:2}"
    } >> "$GITHUB_OUTPUT"
  fi
}

# Legacy Adiscon layout: the policy names a spec in a git repository under
# https://github.com/rsyslog/ instead of a distribution dist-git.  The spec
# and the local files it references are copied into a baseline directory for
# prepare-sources, after the reviewed spec_replacements have been applied.
# Prints the baseline commit SHA.
cmd_fetch_git_baseline() {
  local policy_file="$1"
  local output_dir="$2"
  local clone_dir

  [ -f "$policy_file" ] || die "missing RPM policy: $policy_file"
  clone_dir="$(mktemp -d)"
  trap 'rm -rf "$clone_dir"' RETURN
  python3 - "$policy_file" "$clone_dir" "$output_dir" <<'PY'
import json
import pathlib
import re
import shutil
import subprocess
import sys

policy = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8"))
clone_dir = pathlib.Path(sys.argv[2])
output_dir = pathlib.Path(sys.argv[3])
baseline = policy.get("packaging_baseline")
if not isinstance(baseline, dict):
    raise SystemExit("policy has no packaging_baseline object")
repo = baseline.get("git", "")
ref = baseline.get("ref", "")
spec_rel = baseline.get("spec", "")
sources_rel = baseline.get("sources", "")
if not re.fullmatch(r"https://github\.com/rsyslog/[A-Za-z0-9._-]+", repo):
    raise SystemExit(f"packaging_baseline git must be a https://github.com/rsyslog/ repository: {repo}")
if not re.fullmatch(r"[A-Za-z0-9._/-]+", ref) or ref.startswith("-"):
    raise SystemExit(f"invalid packaging_baseline ref: {ref}")
for name, rel in (("spec", spec_rel), ("sources", sources_rel)):
    parts = pathlib.PurePosixPath(rel).parts
    if not rel or rel.startswith("/") or ".." in parts:
        raise SystemExit(f"invalid packaging_baseline {name} path: {rel}")
if not baseline.get("reason", "").strip():
    raise SystemExit("packaging_baseline needs a reason")

subprocess.run(["git", "clone", "--quiet", "--depth", "1", "--branch", ref,
                repo, str(clone_dir)], check=True)
sha = subprocess.run(["git", "-C", str(clone_dir), "rev-parse", "HEAD"],
                     check=True, capture_output=True, text=True).stdout.strip()
spec = (clone_dir / spec_rel).read_text(encoding="utf-8")

for entry in policy.get("spec_replacements", []):
    pattern = entry.get("pattern", "")
    if not pattern or not entry.get("reason", "").strip():
        raise SystemExit("spec_replacements entries need pattern and reason")
    spec, count = re.subn(pattern, entry.get("replacement", ""), spec)
    if count == 0:
        raise SystemExit(f"spec replacement no longer matches the baseline: {pattern}")

if output_dir.exists():
    shutil.rmtree(output_dir)
output_dir.mkdir(parents=True)
(output_dir / "rsyslog.spec").write_text(spec, encoding="utf-8")
sources_dir = clone_dir / sources_rel
for match in re.finditer(r"(?m)^(?:Source|Patch)([0-9]*):\s*(\S+)\s*$", spec):
    number, name = match.groups()
    if match.group(0).startswith("Source") and number in ("", "0"):
        continue
    if "/" in name or "%" in name:
        continue
    source = sources_dir / name
    if not source.is_file():
        raise SystemExit(f"baseline source file is missing: {name}")
    shutil.copy2(source, output_dir / name)
(output_dir / "baseline-commit").write_text(f"{repo}@{sha}\n", encoding="utf-8")
print(sha)
PY
}

cmd_prepare_sources() {
  local baseline_dir="$1"
  local dist_tarball="$2"
  local output_dir="$3"
  local policy_file="$4"
  local feature_contract="$5"
  local version="$6"
  local release="$7"
  local sources_dir specs_dir spec_file tmp_dir source_root

  [ -f "$baseline_dir/rsyslog.spec" ] ||
    die "missing EL packaging spec: $baseline_dir/rsyslog.spec"
  [ -f "$dist_tarball" ] || die "missing dist tarball: $dist_tarball"
  [ -f "$policy_file" ] || die "missing RPM policy: $policy_file"
  [ -f "$feature_contract" ] || die "missing package feature contract: $feature_contract"

  rm -rf "$output_dir"
  sources_dir="$output_dir/SOURCES"
  specs_dir="$output_dir/SPECS"
  mkdir -p "$sources_dir" "$specs_dir"

  find "$baseline_dir" -maxdepth 1 -type f \
    ! -name rsyslog.spec ! -name sources ! -name baseline-commit \
    -exec cp -a {} "$sources_dir/" \;
  cp "$baseline_dir/rsyslog.spec" "$specs_dir/rsyslog.spec"
  spec_file="$specs_dir/rsyslog.spec"

  tmp_dir="$(mktemp -d)"
  trap 'rm -rf "$tmp_dir"' RETURN
  tar -xzf "$dist_tarball" -C "$tmp_dir"
  source_root="$(find "$tmp_dir" -mindepth 1 -maxdepth 1 -type d -print -quit)"
  [ -n "$source_root" ] || die "dist tarball has no source directory"
  [ "$(find "$tmp_dir" -mindepth 1 -maxdepth 1 -type d | wc -l)" -eq 1 ] ||
    die "dist tarball must contain exactly one source directory"
  if [ "$source_root" != "$tmp_dir/rsyslog-$version" ]; then
    mv "$source_root" "$tmp_dir/rsyslog-$version"
  fi
  tar -C "$tmp_dir" -czf "$sources_dir/rsyslog-$version.tar.gz" \
    "rsyslog-$version"

  python3 "$(dirname "$0")/validate-rpm-baseline-patches.py" \
    "$spec_file" "$policy_file" "EL10/Fedora"
  python3 "$(dirname "$0")/rpm-disable-optional-modules.py" \
    "$spec_file" "$policy_file" "EL10/Fedora"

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

if policy.get("supplemental_gssapi_stream_driver"):
    driver = "%{_libdir}/rsyslog/lmnsd_gssapi.so"
    sections = re.compile(
        r"(?m)^%(?P<name>files|description|package|prep|build|install|check|"
        r"clean|changelog|pre|post|preun|postun|pretrans|posttrans|"
        r"[a-z]*trigger[a-z]*)(?:[ \t].*)?$"
    )
    headers = list(sections.finditer(spec))
    matches = [
        (idx, header) for idx, header in enumerate(headers)
        if re.fullmatch(r"%files[ \t]+gssapi(?:[ \t]+-f[ \t]+\S+)*[ \t]*",
                        header.group())
    ]
    if len(matches) != 1:
        raise SystemExit("expected exactly one %files gssapi section")
    idx, header = matches[0]
    end = headers[idx + 1].start() if idx + 1 < len(headers) else len(spec)
    ownership = re.compile(rf"(?m)^[ \t]*(?:%[^\n]*[ \t]+)?{re.escape(driver)}[ \t]*$")
    occurrences = list(ownership.finditer(spec))
    if len(occurrences) > 1 or any(not header.end() < m.start() < end for m in occurrences):
        raise SystemExit("lmnsd_gssapi.so is already assigned outside its unique %files gssapi entry")
    if not occurrences:
        # Keep the new entry under any default attributes declared at the
        # beginning of this native package manifest.
        body_start = header.end() + 1
        defaults = re.match(r"(?:[ \t]*(?:#[^\n]*|%defattr\([^\n]*\))?\n)*",
                            spec[body_start:end])
        insert = body_start + defaults.end()
        spec = spec[:insert] + driver + "\n" + spec[insert:]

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

build_requires = policy.get("supplemental_build_requires", [])
packages = [entry.get("package", "").strip() for entry in build_requires]
if any(not package for package in packages):
    raise SystemExit("policy contains an empty supplemental BuildRequires package")

def has_unconditional_build_requirement(package):
    conditional_depth = 0
    requirement = re.compile(
        rf"^BuildRequires:\s*{re.escape(package)}(?:\s|$)"
    )
    for line in spec.splitlines():
        if re.match(r"^%if(?:arch|narch|os|nos)?(?:\s|$)", line):
            conditional_depth += 1
            continue
        if re.match(r"^%endif(?:\s|$)", line):
            conditional_depth = max(0, conditional_depth - 1)
            continue
        if conditional_depth == 0 and requirement.match(line):
            return True
    return False

for package in packages:
    if has_unconditional_build_requirement(package):
        continue
    spec, count = re.subn(
        r"(?m)^(BuildRequires:\s*autoconf\s*)$",
        rf"\1\nBuildRequires: {package}",
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"could not insert supplemental BuildRequires: {package}")

main_files = policy.get("supplemental_main_files", [])
if not isinstance(main_files, list):
    raise SystemExit("supplemental_main_files must be a list")
for entry in main_files:
    if not isinstance(entry, dict):
        raise SystemExit("supplemental main file entry must be an object")
    path = entry.get("path", "").strip()
    manifest_entry = entry.get("entry", path).strip()
    anchor = entry.get("anchor", "").strip()
    reason = entry.get("reason", "").strip()
    if not path or not manifest_entry or not anchor or not reason:
        raise SystemExit("supplemental main file requires path, anchor, and reason")
    if has_manifest_path(path):
        continue
    spec, count = re.subn(
        rf"(?m)^({re.escape(anchor)}\s*)$",
        rf"\1\n{manifest_entry}",
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"could not add supplemental main file: {path}")

# A native baseline can already ship an overlay module in its base RPM.
# Move only a specifically reviewed, exact base-manifest entry. Other package
# sections and glob-based ownership remain unchanged and checked for ambiguity.
for entry in policy.get("supplemental_main_file_removals", []):
    path = entry["path"].strip()
    if not path or not entry["reason"].strip():
        raise SystemExit("supplemental base file removal requires path and reason")
    lines = spec.splitlines(keepends=True)
    in_main = False
    matches = []
    for index, line in enumerate(lines):
        if main_files_header.fullmatch(line.rstrip("\n")):
            in_main = True
            continue
        if re.match(r"^%files(?:\s|$)", line):
            in_main = False
        if in_main and line.strip() == path:
            matches.append(index)
    if len(matches) != 1:
        raise SystemExit(f"expected exactly one explicit base entry to move: {path}")
    del lines[matches[0]]
    spec = "".join(lines)
    if has_manifest_path(path):
        raise SystemExit(f"base package still owns a moved file: {path}")
    package = entry.get("require_package", "").strip()
    if package:
        if not re.fullmatch(r"[a-z0-9][a-z0-9-]*", package):
            raise SystemExit(f"invalid required package for base file move: {package}")
        requirement = f"Requires: {package} = %{{version}}-%{{release}}"
        if requirement not in spec.splitlines():
            spec, count = re.subn(
                r"(?m)^(Release:[^\n]*)$", rf"\1\n{requirement}", spec, count=1
            )
            if count != 1:
                raise SystemExit(f"missing Release header for base dependency: {package}")

spec, version_count = re.subn(r"(?m)^Version:\s*.*$", f"Version: {version}", spec)
spec, release_count = re.subn(
    r"(?m)^Release:\s*.*$", f"Release: {release}%{{?dist}}", spec
)
spec, source_count = re.subn(
    r"(?m)^Source0:\s*.*$", "Source0: %{name}-%{version}.tar.gz", spec
)
if (version_count, release_count, source_count) != (1, 1, 1):
    raise SystemExit("EL10 spec version/source fields did not match exactly once")

stamp = datetime.now(timezone.utc).strftime("%a %b %d %Y")
entry = (
    f"%changelog\n* {stamp} Adiscon package maintainers "
    f"<release-bot@adiscon.com> - {version}-{release}\n"
    "- Automated rsyslog Enterprise Linux 10 daily stable build.\n\n"
)
spec, changelog_count = re.subn(r"(?m)^%changelog\s*$", entry.rstrip(), spec, count=1)
if changelog_count != 1:
    raise SystemExit("EL10 spec has no unique %changelog marker")

spec_path.write_text(spec, encoding="utf-8")
PY

  python3 "$(dirname "$0")/package-feature-overlay.py" rpm \
    "$spec_file" "$feature_contract" rpm
  # Require at least the library builds that rsyslog is built against.
  python3 "$(dirname "$0")/own-library-requires.py" "$spec_file"

  while IFS= read -r source_url; do
    case "$source_url" in
      http://*|https://*)
        source_file="$sources_dir/${source_url##*/}"
        source_tmp="$(mktemp "$sources_dir/.source.XXXXXX")"
        if ! curl --fail --location --retry 4 --retry-delay 5 --connect-timeout 20 \
          --output "$source_tmp" "$source_url"; then
          case "$source_url" in
            https://archive.apache.org/dist/*)
              fallback_url="https://downloads.apache.org/${source_url#https://archive.apache.org/dist/}"
              echo "warning: retrying unavailable Apache archive source via $fallback_url" >&2
              if ! curl --fail --location --retry 4 --retry-delay 5 --connect-timeout 20 \
                --output "$source_tmp" "$fallback_url"; then
                rm -f "$source_tmp"
                return 1
              fi
              ;;
            *)
              rm -f "$source_tmp"
              return 1
              ;;
          esac
        fi
        mv "$source_tmp" "$source_file"
        ;;
    esac
  done < <(
    rpmspec -P "$spec_file" |
      sed -n 's/^Source[1-9][0-9]*:[[:space:]]*//p'
  )

  rm -rf "$tmp_dir"
  trap - RETURN
}

cmd_build_package() {
  local prepared_dir="$1"
  local mock_config="$2"
  local artifact_dir="$3"
  local build_log="$4"
  local expected_evr="$5"
  local arch="$6"
  local srpm rpm_file actual_evr rc

  rm -rf "$artifact_dir"
  mkdir -p "$artifact_dir/srpm" "$artifact_dir/rpms"

  set +e
  mock -r "$mock_config" --clean --buildsrpm \
    --spec "$prepared_dir/SPECS/rsyslog.spec" \
    --sources "$prepared_dir/SOURCES" \
    --resultdir "$artifact_dir/srpm" 2>&1 | tee "$build_log"
  rc=${PIPESTATUS[0]}
  set -e
  [ "$rc" -eq 0 ] || return "$rc"

  srpm="$(find "$artifact_dir/srpm" -maxdepth 1 -type f -name '*.src.rpm' -print -quit)"
  [ -n "$srpm" ] || die "mock did not produce a source RPM"

  set +e
  mock -r "$mock_config" --clean --rebuild "$srpm" \
    --resultdir "$artifact_dir/rpms" 2>&1 | tee -a "$build_log"
  rc=${PIPESTATUS[0]}
  set -e
  [ "$rc" -eq 0 ] || return "$rc"

  rpm_file="$(find "$artifact_dir/rpms" -maxdepth 1 -type f \
    -name "rsyslog-[0-9]*.${arch}.rpm" ! -name '*-debuginfo-*' -print -quit)"
  [ -n "$rpm_file" ] || die "mock did not produce the base rsyslog RPM"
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
}

cmd_sign_rpms() {
  local artifact_dir="$1"
  local fingerprint="$2"
  local rpm_file rpm_check

  [ -n "$fingerprint" ] || die "RPM signing fingerprint is empty"
  command -v rpmsign >/dev/null || die "rpmsign is not installed"

  while IFS= read -r -d '' rpm_file; do
    rpmsign --addsign \
      --define "_gpg_name $fingerprint" \
      --define '__gpg /usr/bin/gpg' \
      "$rpm_file"
    [ "$(rpm -qp --qf '%{RSAHEADER:pgpsig}' "$rpm_file")" != '(none)' ] ||
      die "RPM has no RSA header signature: $rpm_file"
    rpm_check="$(rpm --checksig --verbose "$rpm_file" 2>&1 || true)"
    printf '%s\n' "$rpm_check" | grep -q 'Payload SHA256 digest: OK' ||
      die "RPM signature verification failed: $rpm_file"
  done < <(find "$artifact_dir" -type f -name '*.rpm' -print0)
}

create_repo_generation() {
  local package_dir="$1"
  local previous_dir="$2"
  local output_dir="$3"
  local package_kind="$4"
  local new_dir merge_dir

  new_dir="$(mktemp -d)"
  merge_dir="$(mktemp -d)"
  trap 'rm -rf "$new_dir" "$merge_dir"' RETURN
  mkdir -p "$new_dir/Packages"
  case "$package_kind" in
    binary)
      find "$package_dir" -maxdepth 1 -type f -name '*.rpm' \
        ! -name '*.src.rpm' -exec cp -a {} "$new_dir/Packages/" \;
      ;;
    source)
      # Every architecture builds the same source RPM, but the bytes differ
      # (build time, signature).  Keep the first one that the index lists:
      # a second copy under the same file name would replace the published
      # file while the merged index still names the first checksum.
      local listed srpm
      listed="$(repo_package_entries "$previous_dir" | awk '{print $5}')" ||
        die "cannot read the package list of $previous_dir"
      while IFS= read -r -d '' srpm; do
        if grep -Fqx "Packages/${srpm##*/}" <<< "$listed"; then
          echo "Keeping the listed ${srpm##*/}; skipping this build's copy"
          continue
        fi
        cp -a "$srpm" "$new_dir/Packages/"
      done < <(find "$package_dir" -maxdepth 1 -type f -name '*.src.rpm' -print0)
      ;;
    *) die "unknown repository package kind: $package_kind" ;;
  esac
  createrepo_c --quiet "$new_dir"

  rm -rf "$output_dir"
  mkdir -p "$output_dir/Packages"
  cp -a "$new_dir/Packages/." "$output_dir/Packages/"
  # An S3 sync of a missing first-run prefix can still leave an empty local
  # repodata directory. Only merge when it contains an actual repository.
  if [ -f "$previous_dir/repodata/repomd.xml" ]; then
    # Drop expired daily versions from the previous generation before the
    # merge (only when the workflow sets ARCHIVE_RETENTION=daily-stable).
    python3 "$(dirname "${BASH_SOURCE[0]}")/daily-retention.py" \
      filter-rpm-repodata "$previous_dir" "$new_dir"
    mergerepo_c --all --omit-baseurl \
      --repo "file://$previous_dir" \
      --repo "file://$new_dir" \
      --outputdir "$merge_dir"
    cp -a "$merge_dir/repodata" "$output_dir/repodata"
  else
    cp -a "$new_dir/repodata" "$output_dir/repodata"
  fi

  rm -rf "$new_dir" "$merge_dir"
  trap - RETURN
}

cmd_generate_repo() {
  local artifact_dir="$1"
  local repo_dir="$2"
  local arch="$3"
  local fingerprint="$4"
  local passphrase_file="$5"
  local previous_dir work_dir repo_subdir

  [ -n "$fingerprint" ] || die "repository signing fingerprint is empty"
  [ -n "$repo_dir" ] || die "repository output directory is empty"
  [ -n "$arch" ] || die "repository architecture is empty"
  [ -f "$passphrase_file" ] || die "missing repository signing passphrase file"
  command -v createrepo_c >/dev/null || die "createrepo_c is not installed"
  command -v mergerepo_c >/dev/null || die "mergerepo_c is not installed"

  previous_dir="$(mktemp -d)"
  work_dir="$(mktemp -d)"
  trap 'rm -rf "$previous_dir" "$work_dir"' RETURN
  for repo_subdir in "$arch" SRPMS; do
    mkdir -p "$previous_dir/$repo_subdir"
    if [ -d "$repo_dir/$repo_subdir/repodata" ]; then
      cp -a "$repo_dir/$repo_subdir/repodata" \
        "$previous_dir/$repo_subdir/repodata"
    fi
  done

  create_repo_generation \
    "$artifact_dir/rpms" "$previous_dir/$arch" "$work_dir/$arch" binary
  create_repo_generation \
    "$artifact_dir/srpm" "$previous_dir/SRPMS" "$work_dir/SRPMS" source

  # Packages written by an earlier generate-repo call of this run (the
  # source RPMs of the first architecture) stay part of the publication.
  if [ -d "$repo_dir/SRPMS/Packages" ]; then
    find "$repo_dir/SRPMS/Packages" -maxdepth 1 -type f -name '*.rpm' \
      -exec sh -c 'for f; do [ -e "$0/${f##*/}" ] || cp -a "$f" "$0/"; done' \
      "$work_dir/SRPMS/Packages" {} +
  fi
  rm -rf "${repo_dir:?}/$arch" "$repo_dir/SRPMS"
  mkdir -p "$repo_dir"
  mv "$work_dir/$arch" "$repo_dir/$arch"
  mv "$work_dir/SRPMS" "$repo_dir/SRPMS"

  for repo_subdir in "$arch" SRPMS; do
    gpg --batch --yes --pinentry-mode loopback \
      --passphrase-file "$passphrase_file" \
      --local-user "$fingerprint" \
      --armor --detach-sign \
      --output "$repo_dir/$repo_subdir/repodata/repomd.xml.asc" \
      "$repo_dir/$repo_subdir/repodata/repomd.xml"
  done
  gpg --batch --armor --export "$fingerprint" \
    > "$repo_dir/rsyslog-archive-keyring.asc"

  rm -rf "$previous_dir" "$work_dir"
  trap - RETURN
}

# Download <url> to <file>.  Returns 0 on success, 4 if the server answered
# HTTP 404 and 1 on any other failure.  <file> exists only on success.
# Only HTTPS is accepted (also for redirects) unless the test hook
# ARCHIVE_FETCH_ALLOW_HTTP=true is set.
http_fetch() {
  local url="$1"
  local out="$2"
  local code rc=0
  local -a proto=(--proto '=https' --proto-redir '=https')

  # Test hook: also allow plain http for a loopback server.  The array is
  # never left empty, since bash 3.2 (macOS) treats "${a[@]}" of an empty
  # array as unbound under set -u.
  if [ "${ARCHIVE_FETCH_ALLOW_HTTP:-false}" = true ]; then
    proto=(--proto '=http,https' --proto-redir '=http,https')
  fi
  code="$(
    curl -sS -L --fail "${proto[@]}" --retry "${ARCHIVE_FETCH_RETRIES:-3}" \
      -H 'Cache-Control: no-cache' \
      -o "$out" -w '%{http_code}' "$url"
  )" || rc=$?
  [ "$rc" -ne 0 ] || return 0
  rm -f "$out"
  [ "$code" != 404 ] || return 4
  echo "download of $url failed (curl exit $rc, HTTP ${code:-none})" >&2
  return 1
}

# Print one "<href> <sha256> <size|->" line per <data> entry of the repomd.xml
# <file>.  The caller has verified the signature already, but the content is
# still parsed defensively: no DTD or entity declarations, only sha256
# checksums, and every location must be a plain file directly in repodata/.
repomd_data_entries() {
  python3 -I - "$1" <<'PY'
import re
import sys
import xml.etree.ElementTree as ET
from xml.parsers import expat

REPO = "{http://linux.duke.edu/metadata/repo}"
XML_BASE = "{http://www.w3.org/XML/1998/namespace}base"
HREF = re.compile(r"^repodata/[A-Za-z0-9._+~-]+$")


def fail(message):
    raise SystemExit(f"repomd.xml: {message}")


def refuse(*_args):
    fail("DTD and entity declarations are not allowed")


path = sys.argv[1]
with open(path, "rb") as stream:
    content = stream.read(4 * 1024 * 1024 + 1)
if len(content) > 4 * 1024 * 1024:
    fail("file is unreasonably large")
# Refuse DTDs and entity declarations with a plain expat pass first, then
# build the tree from the same bytes.
guard = expat.ParserCreate()
guard.StartDoctypeDeclHandler = refuse
guard.EntityDeclHandler = refuse
guard.UnparsedEntityDeclHandler = refuse
try:
    guard.Parse(content, True)
    root = ET.fromstring(content)
except (expat.ExpatError, ET.ParseError) as error:
    fail(f"not well-formed XML: {error}")
if root.tag != REPO + "repomd":
    fail("root element is not repomd")

seen = set()
for data in root.findall(REPO + "data"):
    location = data.find(REPO + "location")
    if location is None:
        fail("data entry without location")
    if location.get(XML_BASE) is not None:
        fail("xml:base in a location is not allowed")
    href = location.get("href") or ""
    if not HREF.match(href) or href.split("/")[1] in (".", ".."):
        fail(f"unsafe location href: {href!r}")
    if href in seen:
        fail(f"location listed twice: {href}")
    seen.add(href)
    checksum = data.find(REPO + "checksum")
    if checksum is None or checksum.get("type") != "sha256":
        fail(f"{href}: checksum is missing or not sha256")
    digest = (checksum.text or "").strip().lower()
    if not re.fullmatch(r"[0-9a-f]{64}", digest):
        fail(f"{href}: malformed sha256 checksum")
    size = data.find(REPO + "size")
    size_text = "-"
    if size is not None:
        size_text = (size.text or "").strip()
        if not re.fullmatch(r"(0|[1-9][0-9]*)", size_text):
            fail(f"{href}: malformed size")
    print(f"{href} {digest} {size_text}")
PY
}

# Read the current metadata of a published RPM archive into <repo-dir> so
# that generate-repo can merge the new build into it.  For every
# <repo-subdir> (<arch> and SRPMS), repodata/repomd.xml must carry a
# detached signature (repomd.xml.asc) made by the archive signing key from
# the local GPG keyring and no other key, and every file listed in
# repomd.xml must match its sha256 and size.  Any failure is fatal; only a
# repomd.xml answered with HTTP 404 (a first publication into an empty
# prefix) starts that repository from scratch.  A compromised web server
# therefore cannot inject entries that would be re-signed.  A 404 is
# trusted only if <public-url>/publication-status.json, which the server
# writes after applying a publication, is 404 as well (checked at most once
# per run).  If that file exists, the prefix was published before and the
# missing repomd.xml is an error: fail, unless ARCHIVE_ALLOW_EMPTY_INDEX=true
# (manual recovery).
cmd_fetch_verified_metadata() (
  [ "$#" -ge 4 ] ||
    die "usage: fetch-verified-metadata <public-url> <repo-dir> <expected-fingerprint> <repo-subdir>..."
  local public_url="${1%/}"
  local repo_dir="$2"
  local expected_fpr="$3"
  local tmp_dir cleanup_command rc subdir actual_fpr status entries
  local href digest size actual_digest actual_size name stage
  local published=""
  shift 3

  for tool in curl gpg gpgv python3 sha256sum; do
    command -v "$tool" >/dev/null 2>&1 || die "$tool not found"
  done
  [[ "$expected_fpr" =~ ^[0-9A-Fa-f]{40,64}$ ]] ||
    die "invalid expected key fingerprint: $expected_fpr"
  expected_fpr="$(printf '%s' "$expected_fpr" | tr '[:lower:]' '[:upper:]')"
  for subdir in "$@"; do
    [[ "$subdir" =~ ^[A-Za-z0-9_+-][A-Za-z0-9._+-]*$ ]] ||
      die "invalid repository subdirectory: $subdir"
  done

  tmp_dir="$(mktemp -d)"
  printf -v cleanup_command 'rm -rf -- %q' "$tmp_dir"
  # Expand now because function-local variables are unavailable to an EXIT trap.
  # shellcheck disable=SC2064
  trap "$cleanup_command" EXIT

  # Never merge into metadata left over from an earlier attempt.
  for subdir in "$@"; do
    rm -rf "${repo_dir:?}/$subdir/repodata"
    mkdir -p "$repo_dir/$subdir"
  done

  gpg --batch --export "$expected_fpr" > "$tmp_dir/keyring.gpg"
  [ -s "$tmp_dir/keyring.gpg" ] ||
    die "archive signing key $expected_fpr is not in the local keyring"
  actual_fpr="$(
    gpg --batch --show-keys --with-colons "$tmp_dir/keyring.gpg" |
      awk -F: '$1 == "pub" { keys++ } $1 == "fpr" && !fpr { fpr = $10 }
        END { if (keys == 1) print fpr }'
  )"
  [ "$(printf '%s' "$actual_fpr" | tr '[:lower:]' '[:upper:]')" = \
    "$expected_fpr" ] ||
    die "exported keyring does not hold exactly the key $expected_fpr"

  for subdir in "$@"; do
    stage="$tmp_dir/stage/$subdir"
    mkdir -p "$stage"
    rc=0
    http_fetch "$public_url/$subdir/repodata/repomd.xml" \
      "$stage/repomd.xml" || rc=$?
    case "$rc" in
      0) ;;
      4)
        if [ -z "$published" ]; then
          rc=0
          http_fetch "$public_url/publication-status.json" \
            "$tmp_dir/publication-status.json" || rc=$?
          case "$rc" in
            0) published=yes ;;
            4) published=no ;;
            *) die "cannot determine whether $public_url has been published before" ;;
          esac
        fi
        if [ "$published" = no ]; then
          log_warning "$public_url/$subdir/repodata/repomd.xml does not exist" \
            "(HTTP 404) and $public_url/publication-status.json does not" \
            "exist: first publication into an empty prefix, starting" \
            "$subdir from scratch"
        elif [ "${ARCHIVE_ALLOW_EMPTY_INDEX:-}" = true ]; then
          log_warning "ARCHIVE_ALLOW_EMPTY_INDEX=true: $public_url/$subdir/repodata/repomd.xml" \
            "is missing although the prefix has been published" \
            "($public_url/publication-status.json exists); starting $subdir" \
            "from scratch, previously published packages will NOT be in the new metadata"
        else
          die "index $public_url/$subdir/repodata/repomd.xml is missing" \
            "although the prefix has been published" \
            "($public_url/publication-status.json exists); refusing to start" \
            "from scratch (manual recovery: ARCHIVE_ALLOW_EMPTY_INDEX=true)"
        fi
        rm -rf "$stage"
        continue
        ;;
      *) die "cannot read the current archive state from $public_url/$subdir" ;;
    esac
    http_fetch "$public_url/$subdir/repodata/repomd.xml.asc" \
      "$stage/repomd.xml.asc" ||
      die "cannot download $subdir/repodata/repomd.xml.asc"

    # Accept a signature only from the archive key itself (a signing
    # subkey reports the primary key fingerprint in VALIDSIG).
    status="$(
      gpgv --keyring "$tmp_dir/keyring.gpg" --status-fd 1 \
        "$stage/repomd.xml.asc" "$stage/repomd.xml" 2>/dev/null
    )" || die "$subdir/repodata/repomd.xml is not signed by archive key $expected_fpr"
    printf '%s\n' "$status" | awk -v fpr="$expected_fpr" '
      $1 == "[GNUPG:]" && $2 == "VALIDSIG" { valid++; if (toupper($NF) == fpr) ok++ }
      $1 == "[GNUPG:]" && $2 ~ /^(BADSIG|ERRSIG|EXPKEYSIG|REVKEYSIG)$/ { bad = 1 }
      END { exit !(valid == 1 && ok == 1 && !bad) }' ||
      die "$subdir/repodata/repomd.xml is not signed solely by archive key $expected_fpr"

    entries="$(repomd_data_entries "$stage/repomd.xml")" ||
      die "$subdir/repodata/repomd.xml is not acceptable"
    while IFS=' ' read -r href digest size; do
      [ -n "$href" ] || continue
      name="${href#repodata/}"
      http_fetch "$public_url/$subdir/$href" "$stage/$name" ||
        die "cannot download $subdir/$href listed in repomd.xml"
      actual_digest="$(sha256sum "$stage/$name" | awk '{print $1}')"
      [ "$actual_digest" = "$digest" ] ||
        die "$subdir/$href does not match the sha256 in repomd.xml"
      if [ "$size" != "-" ]; then
        actual_size="$(wc -c < "$stage/$name" | tr -d ' ')"
        [ "$actual_size" = "$size" ] ||
          die "$subdir/$href does not match the size in repomd.xml"
      fi
      echo "Verified current $subdir/$href ($digest)"
    done <<< "$entries"
  done

  # Only completely verified metadata reaches <repo-dir>.
  for subdir in "$@"; do
    [ -d "$tmp_dir/stage/$subdir" ] || continue
    mkdir -p "$repo_dir/$subdir/repodata"
    find "$tmp_dir/stage/$subdir" -maxdepth 1 -type f -exec \
      sh -c 'dest="$1"; shift; mv -- "$@" "$dest"/' sh \
      "$repo_dir/$subdir/repodata" {} +
  done
)

# Print one "<name> <arch> <epoch>:<ver>-<rel> <sha256> <href>" line per
# package of the primary metadata of the repository <repo-subdir-dir>, whose
# repodata/repomd.xml and listed files fetch-verified-metadata has already
# verified.  Nothing is printed if the repository has no metadata yet.  The
# primary checksum is checked again and every location must be a plain file
# directly below Packages/.
repo_package_entries() {
  [ -f "$1/repodata/repomd.xml" ] || return 0
  python3 -I - "$1" <<'PY'
import gzip
import hashlib
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

REPO = "{http://linux.duke.edu/metadata/repo}"
COMMON = "{http://linux.duke.edu/metadata/common}"
HREF = re.compile(r"^Packages/[A-Za-z0-9._+~^-]+\.rpm$")
FIELD = re.compile(r"^[A-Za-z0-9._+~^-]+$")


def fail(message):
    raise SystemExit(f"package metadata: {message}")


root_dir = pathlib.Path(sys.argv[1])
repomd = ET.parse(root_dir / "repodata" / "repomd.xml").getroot()
primary = repomd.find(REPO + "data[@type='primary']")
if primary is None:
    fail("repomd.xml has no primary entry")
href = primary.find(REPO + "location").get("href")
digest = primary.findtext(REPO + "checksum").strip().lower()
path = root_dir / href
if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
    fail(f"{href} does not match its sha256 in repomd.xml")
opener = gzip.open if href.endswith(".gz") else open
with opener(path, "rb") as stream:
    for _, element in ET.iterparse(stream, events=("end",)):
        if element.tag != COMMON + "package":
            continue
        name = element.findtext(COMMON + "name") or ""
        arch = element.findtext(COMMON + "arch") or ""
        version = element.find(COMMON + "version")
        checksum = element.find(COMMON + "checksum")
        location = element.find(COMMON + "location")
        if version is None or checksum is None or location is None:
            fail(f"incomplete entry for {name!r}")
        evr = "{}:{}-{}".format(
            version.get("epoch") or "0", version.get("ver") or "", version.get("rel") or ""
        )
        package_href = location.get("href") or ""
        package_digest = (checksum.text or "").strip().lower()
        if checksum.get("type") != "sha256" or not re.fullmatch(r"[0-9a-f]{64}", package_digest):
            fail(f"{name}: checksum is missing or not sha256")
        if not HREF.match(package_href) or location.get(
            "{http://www.w3.org/XML/1998/namespace}base"
        ) is not None:
            fail(f"{name}: unsafe location href {package_href!r}")
        if not all(FIELD.match(value) for value in (name, arch)) or not re.fullmatch(
            r"[0-9]+:[A-Za-z0-9._+~^]+-[A-Za-z0-9._+~^]+", evr
        ):
            fail(f"unexpected package fields: {name!r} {arch!r} {evr!r}")
        print(f"{name} {arch} {evr} {package_digest} {package_href}")
        element.clear()
PY
}

# Read "<name> <arch> <epoch>:<ver>-<rel> ..." lines (repo_package_entries)
# on stdin and print only the line with the highest EVR (RPM ordering) of
# every name and arch.
newest_package_entries() {
  python3 -I -c '
import sys


def segments(text):
    i = 0
    while i < len(text):
        c = text[i]
        if c in "~^":
            yield c
            i += 1
        elif c.isdigit():
            j = i
            while j < len(text) and text[j].isdigit():
                j += 1
            yield ("n", text[i:j])
            i = j
        elif c.isalpha():
            j = i
            while j < len(text) and text[j].isalpha():
                j += 1
            yield ("a", text[i:j])
            i = j
        else:
            i += 1


def vercmp(a, b):
    """rpmvercmp(): -1, 0 or 1."""
    if a == b:
        return 0
    sa, sb = list(segments(a)), list(segments(b))
    i = 0
    while True:
        x = sa[i] if i < len(sa) else None
        y = sb[i] if i < len(sb) else None
        i += 1
        if x == "~" or y == "~":
            if x != "~":
                return 1
            if y != "~":
                return -1
            continue
        if x == "^" or y == "^":
            if x is None:
                return -1
            if y is None:
                return 1
            if x != "^":
                return 1
            if y != "^":
                return -1
            continue
        if x is None or y is None:
            if x is None and y is None:
                return 0
            return -1 if x is None else 1
        if x[0] != y[0]:
            return 1 if x[0] == "n" else -1
        if x[0] == "n":
            p, q = int(x[1]), int(y[1])
        else:
            p, q = x[1], y[1]
        if p != q:
            return 1 if p > q else -1


def evrcmp(a, b):
    ea, rest_a = a.split(":", 1)
    eb, rest_b = b.split(":", 1)
    if int(ea) != int(eb):
        return 1 if int(ea) > int(eb) else -1
    va, ra = rest_a.rsplit("-", 1)
    vb, rb = rest_b.rsplit("-", 1)
    return vercmp(va, vb) or vercmp(ra, rb)


best = {}
for line in sys.stdin:
    fields = line.split()
    if not fields:
        continue
    key = (fields[0], fields[1])
    if key not in best or evrcmp(fields[2], best[key][2]) > 0:
        best[key] = fields
for key in sorted(best):
    print(" ".join(best[key]))
'
}

# Copy the newest package of every name and arch of the repository
# <source-url>/<repo-subdir>, which must be signed by <expected-fingerprint>
# (see fetch-verified-metadata), into
# <dest-dir>, byte for byte, unless the verified metadata already in
# <repo-dir>/<repo-subdir> lists the same package.  Every download must match
# the sha256 of the signed source metadata.  A package that the target index
# lists with the same name, arch and EVR but other content is an error,
# because the copy could never be published under the same file name.  The
# packages keep their original signatures: run this after sign-rpms.
cmd_import_packages() (
  [ "$#" -eq 5 ] ||
    die "usage: import-packages <source-url> <expected-fingerprint> <repo-dir> <repo-subdir> <dest-dir>"
  local source_url="${1%/}"
  local expected_fpr="$2"
  local repo_dir="$3"
  local subdir="$4"
  local dest_dir="$5"
  local tmp_dir cleanup_command name arch evr digest href file
  local previous_digest previous_entries source_entries imported=0 present=0
  local -A previous=()

  tmp_dir="$(mktemp -d)"
  printf -v cleanup_command 'rm -rf -- %q' "$tmp_dir"
  # shellcheck disable=SC2064 # expand now, locals are gone in the trap
  trap "$cleanup_command" EXIT

  # Run in a child shell: fetch-verified-metadata installs its own EXIT trap.
  bash "${BASH_SOURCE[0]}" fetch-verified-metadata \
    "$source_url" "$tmp_dir/source" "$expected_fpr" "$subdir" ||
    die "cannot verify the metadata of $source_url/$subdir"

  previous_entries="$(repo_package_entries "$repo_dir/$subdir")" ||
    die "cannot read the package list of $repo_dir/$subdir"
  source_entries="$(repo_package_entries "$tmp_dir/source/$subdir")" ||
    die "cannot read the package list of $source_url/$subdir"
  source_entries="$(newest_package_entries <<< "$source_entries")" ||
    die "cannot select the newest packages of $source_url/$subdir"
  while IFS=' ' read -r name arch evr digest href; do
    [ -n "$name" ] || continue
    previous["$name $arch $evr"]="$digest"
  done <<< "$previous_entries"

  mkdir -p "$dest_dir"
  while IFS=' ' read -r name arch evr digest href; do
    [ -n "$name" ] || continue
    previous_digest="${previous["$name $arch $evr"]:-}"
    if [ -n "$previous_digest" ]; then
      [ "$previous_digest" = "$digest" ] ||
        die "$name-$evr.$arch is already published with other content"
      present=$((present + 1))
      continue
    fi
    file="$dest_dir/${href#Packages/}"
    [ ! -e "$file" ] || die "$file exists already"
    http_fetch "$source_url/$subdir/$href" "$file.part" ||
      die "cannot download $source_url/$subdir/$href"
    [ "$(sha256sum "$file.part" | awk '{print $1}')" = "$digest" ] || {
      rm -f "$file.part"
      die "$subdir/$href does not match the sha256 in the signed metadata"
    }
    mv "$file.part" "$file"
    echo "Imported $subdir/$href ($digest)"
    imported=$((imported + 1))
  done <<< "$source_entries"
  echo "Imported $imported package(s) from $source_url/$subdir, $present already listed"
)

cmd_verify_repo() {
  local repo_url="$1"
  local arch="$2"
  local expected_evr="$3"
  local expected_fingerprint="$4"
  local verify_dir actual_fingerprint primary_href

  verify_dir="$(mktemp -d)"
  trap 'rm -rf "$verify_dir"' RETURN
  curl --fail --silent --show-error --location \
    "$repo_url/rsyslog-archive-keyring.asc" --output "$verify_dir/key.asc"
  actual_fingerprint="$(
    gpg --batch --show-keys --with-colons "$verify_dir/key.asc" |
      awk -F: '$1 == "fpr" { print $10; exit }'
  )"
  [ "$actual_fingerprint" = "$expected_fingerprint" ] ||
    die "archive key fingerprint $actual_fingerprint does not match expected fingerprint"
  # EL10 GnuPG creates a .kbx file when importing into a custom keyring, while
  # gpgv opens the literal path it is given. Dearmor the public key so every
  # supported verifier gets the same keyring format and filename.
  gpg --batch --yes --dearmor --output "$verify_dir/keyring.gpg" \
    "$verify_dir/key.asc"
  curl --fail --silent --show-error --location \
    "$repo_url/$arch/repodata/repomd.xml" --output "$verify_dir/repomd.xml"
  curl --fail --silent --show-error --location \
    "$repo_url/$arch/repodata/repomd.xml.asc" --output "$verify_dir/repomd.xml.asc"
  gpgv --keyring "$verify_dir/keyring.gpg" \
    "$verify_dir/repomd.xml.asc" "$verify_dir/repomd.xml"
  primary_href="$(
    python3 - "$verify_dir/repomd.xml" <<'PY'
import sys
import xml.etree.ElementTree as ET

root = ET.parse(sys.argv[1]).getroot()
namespace = {"repo": "http://linux.duke.edu/metadata/repo"}
location = root.find("repo:data[@type='primary']/repo:location", namespace)
if location is None or not location.get("href"):
    raise SystemExit("primary package metadata is missing from repomd.xml")
print(location.get("href"))
PY
  )"
  case "$primary_href" in
    repodata/*/../* | repodata/../* | repodata/*/./*)
      die "unsafe primary metadata path in repomd.xml: $primary_href"
      ;;
    repodata/*) ;;
    *) die "unsafe primary metadata path in repomd.xml: $primary_href" ;;
  esac
  curl --fail --silent --show-error --location \
    "$repo_url/$arch/$primary_href" --output "$verify_dir/primary.xml.gz"
  python3 - "$verify_dir/repomd.xml" "$verify_dir/primary.xml.gz" \
    "$expected_evr" <<'PY'
import gzip
import hashlib
import sys
import xml.etree.ElementTree as ET

repomd_path = sys.argv[1]
metadata_path = sys.argv[2]
expected_evr = sys.argv[3]
repo_namespace = {"repo": "http://linux.duke.edu/metadata/repo"}
common_namespace = {"common": "http://linux.duke.edu/metadata/common"}
repomd = ET.parse(repomd_path).getroot()
primary = repomd.find("repo:data[@type='primary']", repo_namespace)
checksum = primary.find("repo:checksum", repo_namespace) if primary is not None else None
if checksum is None or not checksum.get("type") or not checksum.text:
    raise SystemExit("primary package metadata checksum is missing from repomd.xml")
try:
    with open(metadata_path, "rb") as package_metadata:
        digest = hashlib.new(checksum.get("type"), package_metadata.read()).hexdigest()
except ValueError as error:
    raise SystemExit(f"unsupported primary metadata checksum: {error}") from error
if digest != checksum.text.strip():
    raise SystemExit("primary package metadata checksum does not match repomd.xml")
available = set()
with gzip.open(metadata_path, "rb") as metadata:
    for _, element in ET.iterparse(metadata, events=("end",)):
        if element.tag != "{http://linux.duke.edu/metadata/common}package":
            continue
        name = element.findtext("common:name", namespaces=common_namespace)
        if name == "rsyslog":
            version = element.find("common:version", common_namespace)
            if version is not None:
                available.add(f"{version.get('ver')}-{version.get('rel')}")
        element.clear()
if expected_evr not in available:
    versions = ", ".join(sorted(available)) or "none"
    raise SystemExit(
        f"expected rsyslog EVR {expected_evr} is absent; available EVRs: {versions}"
    )
PY
  printf 'Verified signed repository metadata for %s (%s)\n' \
    "$expected_evr" "$arch"

  rm -rf "$verify_dir"
  trap - RETURN
}

cmd_manifest() {
  local artifact_dir="$1"
  local expected_evr="$2"
  local arch="$3"
  local channel="$4"
  local distro="$5"
  local distro_version="$6"

  python3 - "$artifact_dir" "$expected_evr" "$arch" "$channel" \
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
  fetch-git-baseline) shift; cmd_fetch_git_baseline "$@" ;;
  prepare-sources) shift; cmd_prepare_sources "$@" ;;
  build-package) shift; cmd_build_package "$@" ;;
  sign-rpms) shift; cmd_sign_rpms "$@" ;;
  generate-repo) shift; cmd_generate_repo "$@" ;;
  fetch-verified-metadata) shift; cmd_fetch_verified_metadata "$@" ;;
  import-packages) shift; cmd_import_packages "$@" ;;
  verify-repo) shift; cmd_verify_repo "$@" ;;
  manifest) shift; cmd_manifest "$@" ;;
  *) usage; exit 2 ;;
esac
