#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

usage() {
  cat >&2 <<'EOF'
Usage: debian-daily-stable.sh <command> [args...]

Commands:
  version
  stamp-changelog <source-dir> <version>
  build-package <workspace> <source-dir> <dist-tarball> <artifact-dir> <version> <build-log>
  manifest <artifact-dir> <version> <suite> <arch> <channel> <distro> <distro-version>
  generate-repo <artifact-dir> <repo-dir> <suite> <component> <arch>
  fetch-verified-indexes <repo-url> <repo-dir> <suite> <component> <expected-key-fingerprint> <arch>...
  verify-repo <repo-url> <suite> <component> <arch> <version> <expected-key-fingerprint> [require-source-package]
  published-state <repo-url> <work-dir> <suite> <component> <expected-key-fingerprint> <target> <output-json> <arch>...
  self-test

Environment:
  BUILD_INPUTS_FILE              manifest: embed this build-input record
                                 (daily-build-inputs.py record) as
                                 "build_inputs"
  ARCHIVE_RELEASE_LABEL          generate-repo: Release Label (default
                                 "rsyslog daily stable")
  ARCHIVE_RELEASE_CHANNEL        generate-repo: channel name in the Release
                                 Description (default "daily stable")
  ARCHIVE_RELEASE_DESCRIPTION    generate-repo: whole Release Description
                                 (overrides ARCHIVE_RELEASE_CHANNEL)
  ARCHIVE_POOL_PATH              generate-repo: pool directory below
                                 pool/<component> (default "r/rsyslog")
  ARCHIVE_RELEASE_VALID_SECONDS  generate-repo: add Valid-Until (now + seconds)
                                 to Release and InRelease; unset adds none
  ARCHIVE_REQUIRE_VALID_UNTIL    verify-repo: when "true", the signed
                                 InRelease must carry a future Valid-Until
  ARCHIVE_FETCH_ALLOW_HTTP       test hook: also accept plain HTTP URLs
  ARCHIVE_VERIFIED_RELEASE_FILE  fetch-verified-indexes: also store the
                                 verified Release text at this path
  ARCHIVE_ALLOW_EMPTY_INDEX      fetch-verified-indexes: when "true", an
                                 InRelease answered with HTTP 404 starts
                                 from empty indexes even though
                                 <repo-url>/publication-status.json shows
                                 the prefix was published before (manual
                                 recovery only)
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

short_commit_sha() {
  local candidate="${SOURCE_GIT_SHA:-${GITHUB_SHA:-}}"

  if [ -n "$candidate" ] &&
     printf '%s\n' "$candidate" | grep -Eq '^[0-9a-fA-F]{12,64}$'; then
    printf '%.12s\n' "$candidate" | tr '[:upper:]' '[:lower:]'
    return
  fi

  git rev-parse --verify HEAD >/dev/null 2>&1 ||
    die "could not determine git commit from SOURCE_GIT_SHA, GITHUB_SHA, or local HEAD"
  git rev-parse --short=12 HEAD
}

daily_version() {
  local base="$1"
  local date="$2"
  local run="$3"
  local attempt="$4"
  local short_sha="$5"

  printf '%s+daily%s.%s.%s+git%s-1adiscon1\n' \
    "$base" "$date" "$run" "$attempt" "$short_sha"
}

calendar_upstream_version() {
  local build_date="$1" script_dir iso

  [[ "$build_date" =~ ^[0-9]{8}$ ]] ||
    die "rsyslog calendar build date must use YYYYMMDD"
  iso="${build_date:0:4}-${build_date:4:2}-${build_date:6:2}"
  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  python3 "$script_dir/daily-version.py" version "$iso"
}

cmd_version() {
  local base date short_sha run attempt version

  date="${RSYSLOG_BUILD_DATE:-$(date -u +%Y%m%d)}"
  printf '%s\n' "$date" | grep -Eq '^[0-9]{8}$' ||
    die "RSYSLOG_BUILD_DATE must use YYYYMMDD"

  case "${PACKAGE_DISTRO:-}:${PACKAGE_DISTRO_VERSION:-}" in
  ubuntu:?* | debian:?*)
    # Every APT archive target publishes at most one immutable source/package
    # set for a build date, versioned 8.YYMM.D by that date.
    # Run, attempt and Git provenance remain in the publication and package manifests.
    base="$(calendar_upstream_version "$date")"
    version="$base-1adiscon1"
    ;;
  *)
    base="$(base_version)"
    [ -n "$base" ] || die "could not determine base version from configure.ac"
    short_sha="$(short_commit_sha)"
    run="${GITHUB_RUN_NUMBER:-0}"
    attempt="${GITHUB_RUN_ATTEMPT:-1}"
    version="$(daily_version "$base" "$date" "$run" "$attempt" "$short_sha")"
    ;;
  esac

  printf '%s\n' "$version"

  if [ -n "${GITHUB_OUTPUT:-}" ]; then
    {
      printf 'version=%s\n' "$version"
      printf 'upstream_version=%s\n' "${version%%-*}"
      printf 'base_version=%s\n' "$base"
      printf 'archive_date=%s-%s-%s\n' \
        "${date:0:4}" "${date:4:2}" "${date:6:2}"
    } >> "$GITHUB_OUTPUT"
  fi
}

cmd_stamp_changelog() {
  local source_dir="$1"
  local version="$2"
  local suite="${DEBIAN_SUITE:-trixie}"
  local distro_label="${PACKAGE_DISTRO_LABEL:-Debian}"

  [ -d "$source_dir/debian" ] ||
    die "missing debian directory: $source_dir/debian"

  cd "$source_dir"
  export DEBEMAIL="${DEBEMAIL:-release-bot@adiscon.com}"
  export DEBFULLNAME="${DEBFULLNAME:-Adiscon package maintainers}"
  dch --force-distribution --distribution "$suite" --newversion "$version" \
    "Automated rsyslog $distro_label daily stable build."
}

cmd_build_package() {
  local workspace="$1"
  local source_dir="$2"
  local dist_tarball="$3"
  local artifact_dir="$4"
  local version="$5"
  local build_log="$6"
  local upstream_version parent parent_real workspace_real rc

  upstream_version="${version%%-*}"
  parent="$(dirname "$source_dir")"
  parent_real="$(readlink -f "$parent")"
  workspace_real="$(readlink -f "$workspace")"

  [ -f "$workspace/$dist_tarball" ] ||
    die "missing dist tarball: $workspace/$dist_tarball"
  [ -d "$source_dir/debian" ] ||
    die "missing Debian source tree: $source_dir"
  case "$parent_real" in
    /|/tmp|"$workspace_real")
      die "refusing to collect package artifacts from unsafe build parent: $parent_real"
      ;;
  esac

  rm -rf "$artifact_dir"
  mkdir -p "$artifact_dir"
  find "$parent" -maxdepth 1 -type f \
    \( -name '*.deb' -o -name '*.dsc' -o -name '*.changes' -o -name '*.buildinfo' \
       -o -name '*.orig.tar.*' -o -name '*.debian.tar.*' \) \
    -delete

  cp "$workspace/$dist_tarball" "$parent/rsyslog_${upstream_version}.orig.tar.gz"

  cd "$source_dir"
  export DEB_BUILD_OPTIONS="${DEB_BUILD_OPTIONS:-nocheck}"

  set +e
  dpkg-buildpackage -us -uc -j"$(nproc)" 2>&1 | tee "$build_log"
  rc=${PIPESTATUS[0]}
  set -e
  if [ "$rc" -ne 0 ]; then
    return "$rc"
  fi

  if grep -Eq '(^|/)(doc/source|source)/[^:]+:[0-9]+: (CRITICAL|ERROR):|^Sphinx error:' "$build_log"; then
    die "Debian docs build emitted fatal Sphinx/docutils diagnostics"
  fi

  cp "$build_log" "$artifact_dir/build.log"
  find "$parent" -maxdepth 1 -type f \
    \( -name "*_${version}_*.deb" -o -name "*_${version}.dsc" \
       -o -name "*_${version}_*.changes" -o -name "*_${version}_*.buildinfo" \
       -o -name "rsyslog_${upstream_version}.orig.tar.*" \
       -o -name "rsyslog_${version}.debian.tar.*" \) \
    -exec cp -a {} "$artifact_dir/" \;

  find "$artifact_dir" -maxdepth 1 -type f -name '*.deb' | grep -q . ||
    die "no .deb artifacts collected"
  local package
  for package in rsyslog-openssl rsyslog-gnutls rsyslog-omhttp rsyslog-omotel \
    rsyslog-omazuredce rsyslog-standard rsyslog-full; do
    find "$artifact_dir" -maxdepth 1 -type f \
      -name "${package}_*.deb" -print -quit | grep -q . ||
      die "$package DEB was not produced"
  done
  find "$artifact_dir" -maxdepth 1 -type f -name '*.dsc' | grep -q . ||
    die "no .dsc artifact collected"
  find "$artifact_dir" -maxdepth 1 -type f -name '*.changes' | grep -q . ||
    die "no .changes artifact collected"
}

cmd_manifest() {
  local artifact_dir="$1"
  local version="$2"
  local suite="$3"
  local arch="$4"
  local channel="$5"
  local distro="$6"
  local distro_version="$7"

  [ -d "$artifact_dir" ] ||
    die "missing artifact directory: $artifact_dir"

  (
    cd "$artifact_dir"
    find . -maxdepth 1 -type f \
      \( -name '*.deb' -o -name '*.dsc' -o -name '*.changes' -o -name '*.buildinfo' \
         -o -name '*.orig.tar.*' -o -name '*.debian.tar.*' \) \
      -printf '%P\0' | sort -z | xargs -0 -r sha256sum > SHA256SUMS
  )

  python3 - "$artifact_dir" "$version" "$suite" "$arch" \
    "$channel" "$distro" "$distro_version" <<'PY'
import hashlib
import json
import os
import sys

artifact_dir, version, suite, arch, channel, distro, distro_version = sys.argv[1:8]
files = []
release_suffixes = (
    ".deb",
    ".dsc",
    ".changes",
    ".buildinfo",
    ".orig.tar.gz",
    ".orig.tar.xz",
    ".orig.tar.bz2",
    ".debian.tar.gz",
    ".debian.tar.xz",
    ".debian.tar.bz2",
)
for name in sorted(os.listdir(artifact_dir)):
    path = os.path.join(artifact_dir, name)
    if not os.path.isfile(path) or not name.endswith(release_suffixes):
        continue
    with open(path, "rb") as fh:
        # hashlib.file_digest needs Python 3.11; older targets run 3.8-3.10.
        hasher = hashlib.sha256()
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            hasher.update(chunk)
        digest = hasher.hexdigest()
    files.append({"name": name, "sha256": digest, "size": os.path.getsize(path)})

manifest = {
    "schema": 1,
    "package": "rsyslog",
    "version": version,
    "channel": channel,
    "distribution": distro,
    "distribution_version": distro_version,
    "suite": suite,
    "architecture": arch,
    "retention": "daily-90-days-from-publication",
    "git_sha": os.environ.get("SOURCE_GIT_SHA", os.environ.get("GITHUB_SHA", "")),
    "github_run_id": os.environ.get("GITHUB_RUN_ID", ""),
    "github_run_attempt": os.environ.get("GITHUB_RUN_ATTEMPT", ""),
    "github_run_number": os.environ.get("GITHUB_RUN_NUMBER", ""),
    "files": files,
}
# The preflight of later runs compares its build inputs with this record of
# the published package (devtools/release/daily-build-inputs.py).
build_inputs_file = os.environ.get("BUILD_INPUTS_FILE", "")
if build_inputs_file:
    with open(build_inputs_file, encoding="utf-8") as fh:
        manifest["build_inputs"] = json.load(fh)
with open(os.path.join(artifact_dir, "manifest.json"), "w", encoding="utf-8") as fh:
    json.dump(manifest, fh, indent=2, sort_keys=True)
    fh.write("\n")
PY
}

secret_key_fingerprint() {
  gpg --batch --list-secret-keys --with-colons |
    awk -F: '$1 == "fpr" {print $10; exit}'
}

gpg_sign_args() {
  if [ -n "${DEBIAN_DAILY_STABLE_GPG_PASSPHRASE:-}" ]; then
    printf '%s\0' --pinentry-mode loopback \
      --passphrase "$DEBIAN_DAILY_STABLE_GPG_PASSPHRASE"
  fi
}

restore_plain_index() {
  local index_path="$1"

  if [ ! -f "$index_path" ] && [ -f "$index_path.xz" ]; then
    xz -dc "$index_path.xz" > "$index_path"
  elif [ ! -f "$index_path" ]; then
    : > "$index_path"
  fi
}

merge_deb822_indexes() {
  local existing_file="$1"
  local new_file="$2"
  local output_file="$3"
  local kind="$4"

  python3 - "$existing_file" "$new_file" "$output_file" "$kind" <<'PY'
import sys

existing_path, new_path, output_path, kind = sys.argv[1:5]


def paragraphs(path):
    with open(path, "r", encoding="utf-8") as stream:
        text = stream.read().strip()
    return [] if not text else text.split("\n\n")


def fields(paragraph):
    parsed = {}
    current = None
    for line in paragraph.splitlines():
        if line.startswith((" ", "\t")) and current:
            parsed[current] += "\n" + line
            continue
        if ":" not in line:
            continue
        current, value = line.split(":", 1)
        parsed[current] = value.strip()
    return parsed


def key(paragraph):
    data = fields(paragraph)
    if kind == "binary":
        names = ("Package", "Version", "Architecture")
    else:
        names = ("Package", "Version")
    values = tuple(data.get(name, "") for name in names)
    if not all(values):
        raise SystemExit(f"incomplete {kind} index paragraph: {values}")
    return values


merged = {}
order = []
for path in (existing_path, new_path):
    for paragraph in paragraphs(path):
        paragraph_key = key(paragraph)
        if paragraph_key not in merged:
            order.append(paragraph_key)
        merged[paragraph_key] = paragraph

with open(output_path, "w", encoding="utf-8") as stream:
    for paragraph_key in order:
        stream.write(merged[paragraph_key].rstrip() + "\n\n")
PY
}

compress_index() {
  local index_path="$1"

  gzip -9 -n -c "$index_path" > "$index_path.gz"
  xz -9 -c "$index_path" > "$index_path.xz"
}

add_by_hash() {
  local index_path="$1"
  local hash_dir="$2"
  local candidate digest

  mkdir -p "$hash_dir"
  for candidate in "$index_path" "$index_path.gz" "$index_path.xz"; do
    digest="$(sha256sum "$candidate" | awk '{print $1}')"
    cp "$candidate" "$hash_dir/$digest"
  done
}

copy_pool_artifacts() {
  local artifact_dir="$1"
  local pool_dir="$2"
  local path target

  mkdir -p "$pool_dir"
  while IFS= read -r -d '' path; do
    target="$pool_dir/$(basename "$path")"
    if [ -e "$target" ]; then
      if cmp -s "$path" "$target"; then
        continue
      fi
      if [[ "$path" = *.deb ]] && [ "$(dpkg-deb -f "$path" Architecture)" = all ]; then
        # Each native build produces the same profile filename.  Keep the first
        # copy so both architecture indexes and the pool reference one immutable
        # artifact instead of silently overwriting the indexed file.
        continue
      fi
      case "$path" in
        *.dsc|*.orig.tar.*|*.debian.tar.*|*.diff.gz)
          # One source package is built beside each native package set.  The
          # source archive names are stable but their bytes need not be (for
          # example, tar timestamps may differ).  Keep the complete first set
          # so its .dsc checksums and pool files remain consistent.
          continue
          ;;
      esac
      die "conflicting package artifact for pool path: $(basename "$path")"
    fi
    cp -a "$path" "$target"
  done < <(
    find "$artifact_dir" -maxdepth 1 -type f \
      \( -name '*.deb' -o -name '*.dsc' -o -name '*.orig.tar.*' \
         -o -name '*.debian.tar.*' -o -name '*.diff.gz' \) -print0
  )
}

cmd_generate_repo() {
  local artifact_dir="$1"
  local repo_dir="$2"
  local suite="$3"
  local component="$4"
  local arch="$5"
  local key_fpr dist_dir pool_dir pool_path binary_dir source_dir
  local packages_file sources_file
  local -a valid_args=()

  [ -d "$artifact_dir" ] ||
    die "missing artifact directory: $artifact_dir"
  find "$artifact_dir" -maxdepth 1 -type f -name '*.deb' | grep -q . ||
    die "no .deb artifacts in $artifact_dir"
  command -v apt-ftparchive >/dev/null 2>&1 ||
    die "apt-ftparchive not found; install apt-utils"
  if [ -n "${ARCHIVE_RELEASE_VALID_SECONDS:-}" ]; then
    [[ "$ARCHIVE_RELEASE_VALID_SECONDS" =~ ^[1-9][0-9]*$ ]] ||
      die "ARCHIVE_RELEASE_VALID_SECONDS must be a positive number of seconds"
    valid_args=(-o "APT::FTPArchive::Release::ValidTime=$ARCHIVE_RELEASE_VALID_SECONDS")
  fi

  # The index is generated from inside the repository directory below, so
  # all paths must be absolute (callers may pass a relative directory).
  mkdir -p "$repo_dir"
  repo_dir="$(cd "$repo_dir" && pwd)"
  # ARCHIVE_POOL_PATH lets the library prefixes use their own pool name.
  pool_path="pool/$component/${ARCHIVE_POOL_PATH:-r/rsyslog}"
  pool_dir="$repo_dir/$pool_path"
  dist_dir="$repo_dir/dists/$suite"
  binary_dir="$dist_dir/$component/binary-$arch"
  source_dir="$dist_dir/$component/source"
  packages_file="$binary_dir/Packages"
  sources_file="$source_dir/Sources"
  mkdir -p "$binary_dir" "$source_dir"

  restore_plain_index "$packages_file"
  restore_plain_index "$sources_file"
  copy_pool_artifacts "$artifact_dir" "$pool_dir"

  (
    cd "$repo_dir"
    apt-ftparchive \
      -o "APT::FTPArchive::Architecture=$arch" \
      packages "$pool_path" > "$packages_file.new"
    if find "$pool_path" -maxdepth 1 -type f -name '*.dsc' |
       grep -q .; then
      apt-ftparchive sources "$pool_path" > "$sources_file.new"
    else
      : > "$sources_file.new"
    fi
  )

  merge_deb822_indexes "$packages_file" "$packages_file.new" \
    "$packages_file.merged" binary
  merge_deb822_indexes "$sources_file" "$sources_file.new" \
    "$sources_file.merged" source
  mv "$packages_file.merged" "$packages_file"
  mv "$sources_file.merged" "$sources_file"
  # Drop expired daily versions from the indexes (only when the workflow
  # sets ARCHIVE_RETENTION=daily-stable); the host GC deletes their files.
  python3 "$(dirname "${BASH_SOURCE[0]}")/daily-retention.py" \
    filter-deb822 binary "$packages_file"
  python3 "$(dirname "${BASH_SOURCE[0]}")/daily-retention.py" \
    filter-deb822 source "$sources_file"
  rm -f "$packages_file.new" "$sources_file.new"
  compress_index "$packages_file"
  compress_index "$sources_file"

  (
    cd "$repo_dir"
    apt-ftparchive \
      -o "APT::FTPArchive::Release::Origin=Adiscon" \
      -o "APT::FTPArchive::Release::Label=${ARCHIVE_RELEASE_LABEL:-rsyslog daily stable}" \
      -o "APT::FTPArchive::Release::Suite=$suite" \
      -o "APT::FTPArchive::Release::Codename=$suite" \
      -o "APT::FTPArchive::Release::Architectures=${PACKAGE_REPOSITORY_ARCHITECTURES:-$arch}" \
      -o "APT::FTPArchive::Release::Components=$component" \
      -o "APT::FTPArchive::Release::Acquire-By-Hash=yes" \
      -o "APT::FTPArchive::Release::Description=${ARCHIVE_RELEASE_DESCRIPTION:-rsyslog ${PACKAGE_DISTRO_LABEL:-Debian} ${ARCHIVE_RELEASE_CHANNEL:-daily stable} packages}" \
      "${valid_args[@]}" \
      release "dists/$suite" > "dists/$suite/Release"
  )

  add_by_hash "$packages_file" "$binary_dir/by-hash/SHA256"
  add_by_hash "$sources_file" "$source_dir/by-hash/SHA256"

  key_fpr="$(secret_key_fingerprint)"
  [ -n "$key_fpr" ] ||
    die "no GPG secret key available for repository signing"
  gpg --batch --armor --export "$key_fpr" > "$repo_dir/rsyslog-archive-keyring.asc"

  mapfile -d '' -t extra_gpg_args < <(gpg_sign_args)
  gpg --batch --yes "${extra_gpg_args[@]}" --local-user "$key_fpr" \
    --clearsign --output "$dist_dir/InRelease" "$dist_dir/Release"
  gpg --batch --yes "${extra_gpg_args[@]}" --local-user "$key_fpr" \
    --detach-sign --armor --output "$dist_dir/Release.gpg" "$dist_dir/Release"
}

log_warning() {
  if [ "${GITHUB_ACTIONS:-}" = true ]; then
    echo "::warning::$*"
  else
    echo "WARNING: $*" >&2
  fi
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

  # Test hook for the loopback HTTP fixture. Keep the array non-empty for
  # Bash 3.2 on macOS under set -u.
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

# Print "<sha256> <size>" for <path> from the SHA256 section of a verified
# Release text.  Exit 1 if the path is not listed, 2 if listed twice.
release_sha256_entry() {
  awk -v path="$2" '
    /^[^ \t]/ { in_sha = ($0 == "SHA256:"); next }
    in_sha && NF == 3 && $3 == path { entry = $1 " " $2; found++ }
    END {
      if (found == 1) print entry
      exit (found == 0 ? 1 : (found == 1 ? 0 : 2))
    }' "$1"
}

# Check <file> against "<sha256> <size>".
file_matches_entry() {
  local file="$1"
  local entry="$2"
  local actual

  actual="$(sha256sum "$file" | awk '{print $1}') $(wc -c < "$file" | tr -d ' ')"
  [ "$actual" = "$entry" ]
}

# Extract signed Release data into a private temporary file. Redirect stdout
# because affected versions of gpgv leave named output in a .part file
# even after successful verification (GnuPG T8540).
verify_release_text() {
  gpgv --keyring "$1" --output - "$2" > "$3" && [ -s "$3" ]
}

# Read the current indexes of a published archive into <repo-dir> so that
# generate-repo can merge the new build into them.  The published InRelease
# must verify with the archive signing key from the local GPG keyring, and
# every downloaded index must match the SHA-256 and size listed in it.  Any
# failure is fatal; only an InRelease answered with HTTP 404 (a first
# publication into an empty prefix) starts from empty indexes.  A 404 is
# trusted only if <repo-url>/publication-status.json, which the server
# writes after applying a publication, is 404 as well.  If that file
# exists the prefix was published before and the index is wrongly missing:
# fail, unless ARCHIVE_ALLOW_EMPTY_INDEX=true (manual recovery).
cmd_fetch_verified_indexes() (
  [ "$#" -ge 6 ] ||
    die "usage: fetch-verified-indexes <repo-url> <repo-dir> <suite> <component> <expected-key-fingerprint> <arch>..."
  local repo_url="${1%/}"
  local repo_dir="$2"
  local suite="$3"
  local component="$4"
  local expected_key_fpr="$5"
  local tmp_dir cleanup_command rc actual_key_fpr arch rel entry
  local -a index_paths=()
  shift 5

  for tool in curl gpg gpgv sha256sum; do
    command -v "$tool" >/dev/null 2>&1 || die "$tool not found"
  done
  for arch in "$@"; do
    index_paths+=("$component/binary-$arch/Packages.xz")
  done
  index_paths+=("$component/source/Sources.xz")

  tmp_dir="$(mktemp -d)"
  printf -v cleanup_command 'rm -rf -- %q' "$tmp_dir"
  # Expand now because function-local variables are unavailable to an EXIT trap.
  # shellcheck disable=SC2064
  trap "$cleanup_command" EXIT

  # Never merge into indexes left over from an earlier attempt.
  for rel in "${index_paths[@]}"; do
    mkdir -p "$repo_dir/dists/$suite/$(dirname "$rel")"
    rm -f "$repo_dir/dists/$suite/${rel%.xz}" \
      "$repo_dir/dists/$suite/${rel%.xz}.gz" \
      "$repo_dir/dists/$suite/$rel"
  done

  gpg --batch --export "$expected_key_fpr" > "$tmp_dir/keyring.gpg"
  [ -s "$tmp_dir/keyring.gpg" ] ||
    die "archive signing key $expected_key_fpr is not in the local keyring"
  actual_key_fpr="$(
    gpg --batch --show-keys --with-colons "$tmp_dir/keyring.gpg" |
      awk -F: '$1 == "pub" { keys++ } $1 == "fpr" && !fpr { fpr = $10 }
        END { if (keys == 1) print fpr }'
  )"
  [ "$(printf '%s' "$actual_key_fpr" | tr '[:lower:]' '[:upper:]')" = \
    "$(printf '%s' "$expected_key_fpr" | tr '[:lower:]' '[:upper:]')" ] ||
    die "exported keyring does not hold exactly the key $expected_key_fpr"

  rc=0
  http_fetch "$repo_url/dists/$suite/InRelease" "$tmp_dir/InRelease" || rc=$?
  case "$rc" in
    0) ;;
    4)
      rc=0
      http_fetch "$repo_url/publication-status.json" "$tmp_dir/status" || rc=$?
      case "$rc" in
        4)
          log_warning "$repo_url/dists/$suite/InRelease does not exist (HTTP 404)" \
            "and $repo_url/publication-status.json does not exist:" \
            "first publication into an empty archive prefix, starting from empty indexes"
          ;;
        0)
          [ "${ARCHIVE_ALLOW_EMPTY_INDEX:-}" = true ] ||
            die "index $repo_url/dists/$suite/InRelease is missing" \
              "although the prefix has been published ($repo_url/publication-status.json exists);" \
              "refusing to start from empty indexes (manual recovery: ARCHIVE_ALLOW_EMPTY_INDEX=true)"
          log_warning "ARCHIVE_ALLOW_EMPTY_INDEX=true: $repo_url/dists/$suite/InRelease is missing" \
            "although the prefix has been published ($repo_url/publication-status.json exists);" \
            "starting from empty indexes, previously published packages will NOT be in the new index"
          ;;
        *) die "cannot determine whether $repo_url has been published before" ;;
      esac
      exit 0
      ;;
    *) die "cannot read the current archive state from $repo_url" ;;
  esac

  verify_release_text "$tmp_dir/keyring.gpg" "$tmp_dir/InRelease" "$tmp_dir/Release" ||
    die "could not verify and extract published InRelease with archive key $expected_key_fpr"
  awk -v suite="$suite" '$1 == "Codename:" && $2 == suite { found = 1 }
    /^$/ { exit } END { exit !found }' "$tmp_dir/Release" ||
    die "published InRelease is not for suite $suite"

  for rel in "${index_paths[@]}"; do
    rc=0
    entry="$(release_sha256_entry "$tmp_dir/Release" "$rel")" || rc=$?
    case "$rc" in
      0) ;;
      1) die "required index $rel is not listed in the published InRelease" ;;
      *) die "$rel is listed more than once in the published InRelease" ;;
    esac
    http_fetch "$repo_url/dists/$suite/$rel" "$tmp_dir/index" ||
      die "cannot download $rel listed in the published InRelease"
    file_matches_entry "$tmp_dir/index" "$entry" ||
      die "$rel does not match the SHA-256 and size in the published InRelease"
    mkdir -p "$tmp_dir/verified/$(dirname "$rel")"
    mv "$tmp_dir/index" "$tmp_dir/verified/$rel"
    echo "Verified current $rel ($entry)"
  done
  # Only a completely verified set reaches <repo-dir>.
  for rel in "${index_paths[@]}"; do
    mv "$tmp_dir/verified/$rel" "$repo_dir/dists/$suite/$rel"
  done
  # Optional copy of the verified Release text, kept outside <repo-dir> so a
  # publication never picks it up.
  if [ -n "${ARCHIVE_VERIFIED_RELEASE_FILE:-}" ]; then
    cp "$tmp_dir/Release" "$ARCHIVE_VERIFIED_RELEASE_FILE"
  fi
)

# Describe what is published for one target, for the daily stable preflight.
# Writes <output-json> (daily-build-inputs.py published) and exits 0 when the
# signed archive state was read, including the verified "nothing published
# yet" case.  Exits 3 when the state cannot be read or verified: callers must
# not mistake a temporarily unreachable archive for a first publication.
cmd_published_state() (
  [ "$#" -ge 8 ] ||
    die "usage: published-state <repo-url> <work-dir> <suite> <component> <expected-key-fingerprint> <target> <output-json> <arch>..."
  local repo_url="${1%/}"
  local work_dir="$2"
  local suite="$3"
  local component="$4"
  local expected_key_fpr="$5"
  local target="$6"
  local output="$7"
  local script_dir rc
  shift 7

  unavailable() {
    echo "ERROR: published archive state unavailable: $*" >&2
    exit 3
  }

  [ -n "$expected_key_fpr" ] || unavailable "no expected archive signing key fingerprint"
  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  rm -rf "$work_dir"
  mkdir -p "$work_dir/repo"
  export GNUPGHOME="$work_dir/gnupg"
  install -m 700 -d "$GNUPGHOME"

  rc=0
  http_fetch "$repo_url/rsyslog-archive-keyring.asc" "$work_dir/keyring.asc" || rc=$?
  case "$rc" in
    0)
      gpg --batch --quiet --import "$work_dir/keyring.asc" ||
        unavailable "cannot import $repo_url/rsyslog-archive-keyring.asc"
      # Accepts the archive only when its InRelease verifies with the
      # expected key; an InRelease and publication-status.json that are
      # both missing (HTTP 404) leave the indexes empty.
      (ARCHIVE_VERIFIED_RELEASE_FILE="$work_dir/Release" \
        cmd_fetch_verified_indexes "$repo_url" "$work_dir/repo" "$suite" \
        "$component" "$expected_key_fpr" "$@") ||
        unavailable "cannot verify the published indexes of $repo_url"
      ;;
    4)
      # A prefix that was never published has no keyring either.  Only a
      # missing InRelease and publication-status.json confirm that.
      rc=0
      http_fetch "$repo_url/dists/$suite/InRelease" "$work_dir/InRelease" || rc=$?
      [ "$rc" -eq 4 ] ||
        unavailable "$repo_url has an InRelease but no rsyslog-archive-keyring.asc"
      rc=0
      http_fetch "$repo_url/publication-status.json" "$work_dir/status" || rc=$?
      [ "$rc" -eq 4 ] ||
        unavailable "$repo_url was published before but serves no keyring or InRelease"
      ;;
    *) unavailable "cannot download $repo_url/rsyslog-archive-keyring.asc" ;;
  esac

  local -a arch_args=()
  local arch
  for arch in "$@"; do
    arch_args+=(--arch "$arch")
  done
  if [ -f "$work_dir/Release" ]; then
    arch_args+=(--release-file "$work_dir/Release")
  fi
  rc=0
  python3 "$script_dir/daily-build-inputs.py" published \
    --indexes-dir "$work_dir/repo/dists/$suite" \
    --repo-url "$repo_url" \
    --component "$component" \
    --target "$target" \
    "${arch_args[@]}" \
    --output "$output" || rc=$?
  case "$rc" in
    0) ;;
    3) exit 3 ;;
    *) die "could not evaluate the published archive state" ;;
  esac
)

# Fail unless a verified Release text carries a Valid-Until in the future.
check_valid_until() {
  local release="$1"
  local valid_until expiry

  valid_until="$(
    awk '/^$/ { exit } /^Valid-Until: / { sub(/^Valid-Until: /, ""); print; exit }' \
      "$release"
  )"
  [ -n "$valid_until" ] || die "signed InRelease has no Valid-Until field"
  expiry="$(date -u -d "$valid_until" +%s)" ||
    die "cannot parse Valid-Until: $valid_until"
  [ "$expiry" -gt "$(date -u +%s)" ] ||
    die "signed InRelease expired at $valid_until"
}

cmd_verify_repo() (
  local repo_url="$1"
  local suite="$2"
  local component="$3"
  local arch="$4"
  local version="$5"
  local expected_key_fpr="$6"
  local require_source_package="${7:-false}"
  local tmp_dir packages_url_path packages_release_path
  local sources_url_path sources_release_path
  local packages_hash packages_size sources_hash sources_size
  local actual_key_fpr cleanup_command

  command -v curl >/dev/null 2>&1 || die "curl not found"
  command -v gpg >/dev/null 2>&1 || die "gpg not found"
  command -v gpgv >/dev/null 2>&1 || die "gpgv not found"
  command -v xz >/dev/null 2>&1 || die "xz not found"
  [ -n "$expected_key_fpr" ] ||
    die "missing expected signing key fingerprint"
  case "$require_source_package" in
    true|false) ;;
    *) die "require-source-package must be true or false" ;;
  esac

  repo_url="${repo_url%/}"
  packages_url_path="dists/$suite/$component/binary-$arch/Packages.xz"
  packages_release_path="$component/binary-$arch/Packages.xz"
  sources_url_path="dists/$suite/$component/source/Sources.xz"
  sources_release_path="$component/source/Sources.xz"
  tmp_dir="$(mktemp -d)"
  printf -v cleanup_command 'rm -rf -- %q' "$tmp_dir"
  # Expand now because function-local variables are unavailable to an EXIT trap.
  # shellcheck disable=SC2064
  trap "$cleanup_command" EXIT

  curl -fsSL "$repo_url/dists/$suite/InRelease" -o "$tmp_dir/InRelease"
  curl -fsSL "$repo_url/rsyslog-archive-keyring.asc" -o "$tmp_dir/repo-key.asc"
  gpg --batch --dearmor -o "$tmp_dir/repo-key.gpg" "$tmp_dir/repo-key.asc"
  actual_key_fpr="$(
    gpg --batch --show-keys --with-colons "$tmp_dir/repo-key.asc" |
      awk -F: '$1 == "fpr" {print $10; exit}'
  )"
  [ "$(printf '%s' "$actual_key_fpr" | tr '[:lower:]' '[:upper:]')" = \
    "$(printf '%s' "$expected_key_fpr" | tr '[:lower:]' '[:upper:]')" ] ||
    die "published signing key fingerprint $actual_key_fpr does not match expected $expected_key_fpr"
  gpgv --keyring "$tmp_dir/repo-key.gpg" "$tmp_dir/InRelease"
  if [ "${ARCHIVE_REQUIRE_VALID_UNTIL:-false}" = true ]; then
    verify_release_text "$tmp_dir/repo-key.gpg" "$tmp_dir/InRelease" "$tmp_dir/Release" 2>/dev/null ||
      die "could not extract verified Release text from InRelease"
    check_valid_until "$tmp_dir/Release"
  fi

  curl -fsSL "$repo_url/$packages_url_path" -o "$tmp_dir/Packages.xz"
  packages_hash="$(sha256sum "$tmp_dir/Packages.xz" | awk '{print $1}')"
  packages_size="$(wc -c < "$tmp_dir/Packages.xz" | tr -d ' ')"
  awk -v hash="$packages_hash" -v size="$packages_size" \
    -v path="$packages_release_path" \
    '$1 == hash && $2 == size && $3 == path { found = 1 } END { exit !found }' \
    "$tmp_dir/InRelease" ||
    die "Packages.xz checksum is not present in signed InRelease"
  xz -dc "$tmp_dir/Packages.xz" > "$tmp_dir/Packages"

  grep -Fxq "Package: rsyslog" "$tmp_dir/Packages" ||
    die "rsyslog package not found in Packages"
  grep -Fxq "Version: $version" "$tmp_dir/Packages" ||
    die "version $version not found in Packages"

  curl -fsSL "$repo_url/$sources_url_path" -o "$tmp_dir/Sources.xz"
  sources_hash="$(sha256sum "$tmp_dir/Sources.xz" | awk '{print $1}')"
  sources_size="$(wc -c < "$tmp_dir/Sources.xz" | tr -d ' ')"
  awk -v hash="$sources_hash" -v size="$sources_size" \
    -v path="$sources_release_path" \
    '$1 == hash && $2 == size && $3 == path { found = 1 } END { exit !found }' \
    "$tmp_dir/InRelease" ||
    die "Sources.xz checksum is not present in signed InRelease"
  xz -dc "$tmp_dir/Sources.xz" > "$tmp_dir/Sources"
  if [ "$require_source_package" = true ]; then
    grep -Fxq "Package: rsyslog" "$tmp_dir/Sources" ||
      die "rsyslog source package not found in Sources"
    grep -Fxq "Version: $version" "$tmp_dir/Sources" ||
      die "source version $version not found in Sources"
  fi

  rm -rf "$tmp_dir"
  trap - EXIT
)

build_self_test_deb() {
  local root="$1"
  local version="$2"
  local arch="${3:-amd64}"
  local package="${4:-rsyslog}"
  local marker="${5:-$arch}"
  local package_dir="$root/package-$package-$version-$arch"

  install -m 755 -d "$package_dir/DEBIAN" "$package_dir/usr/share/$package"
  printf '%s\n' "$marker" > "$package_dir/usr/share/$package/$marker"
  {
    echo "Package: $package"
    echo "Version: $version"
    echo "Architecture: $arch"
    echo "Maintainer: rsyslog test <test@example.invalid>"
    echo "Description: synthetic daily archive test package"
  } > "$package_dir/DEBIAN/control"
  dpkg-deb --build "$package_dir" "$root/${package}_${version}_${arch}.deb" >/dev/null
}

cmd_self_test() (
  local tmp_dir repo_dir first_artifacts second_artifacts first_all_artifacts second_all_artifacts
  local first_source_artifacts second_source_artifacts third_artifacts fingerprint
  local test_suite test_version
  local cleanup_command

  for tool in apt-ftparchive curl dpkg dpkg-deb gpg gpgv python3 xz; do
    command -v "$tool" >/dev/null 2>&1 ||
      die "$tool is required for self-test"
  done

  test_version="$(
    daily_version 8.2606.0 20260725 9 1 31720a4787d4
  )"
  local day
  for day in {1..9}; do
    [ "$(calendar_upstream_version "2026120$day")" = "8.2612.$day" ] ||
      die "APT calendar versions must not zero-pad the day"
  done
  [ "$(calendar_upstream_version 20261210)" = 8.2612.10 ] &&
    [ "$(calendar_upstream_version 20261231)" = 8.2612.31 ] &&
    [ "$(calendar_upstream_version 20270101)" = 8.2701.1 ] ||
    die "APT calendar version failed date rollover"
  [ "$(calendar_upstream_version 20280229)" = 8.2802.29 ] ||
    die "calendar version rejected a leap day"
  if (calendar_upstream_version 20260229) >/dev/null 2>&1; then
    die "calendar version accepted an invalid date"
  fi
  dpkg --compare-versions "$(calendar_upstream_version 20261209)-1adiscon1" \
    gt '8.2612.0+daily20261207.140.1+gitba288a7d677b-1adiscon1' ||
    die "Ubuntu pilot calendar version must upgrade its published rollback baseline"
  [ "$(PACKAGE_DISTRO=ubuntu PACKAGE_DISTRO_VERSION=26.04 \
    RSYSLOG_BUILD_DATE=20261209 GITHUB_OUTPUT= cmd_version)" = 8.2612.9-1adiscon1 ] ||
    die "Ubuntu 26.04 did not select the calendar package version"
  [ "$(PACKAGE_DISTRO=debian PACKAGE_DISTRO_VERSION=13 \
    RSYSLOG_BUILD_DATE=20261209 GITHUB_OUTPUT= cmd_version)" = 8.2612.9-1adiscon1 ] ||
    die "Debian 13 did not select the calendar package version"
  [ "$(PACKAGE_DISTRO=debian PACKAGE_DISTRO_VERSION=12 \
    RSYSLOG_BUILD_DATE=20261209 GITHUB_OUTPUT='' cmd_version)" = 8.2612.9-1adiscon1 ] ||
    die "a further APT target did not select the calendar package version"
  dpkg --compare-versions 8.2612.9-1adiscon1 \
    gt '8.2612.1+daily20261208.154.1+gite5572218e97e-1adiscon1' ||
    die "Debian calendar version must upgrade its pre-cutover baseline"
  test_suite="${DEBIAN_SUITE:-trixie}"
  dpkg --compare-versions "$test_version" gt 8.2606.0-4 ||
    die "daily version must sort after the Debian packaging baseline"

  tmp_dir="$(mktemp -d)"
  printf -v cleanup_command 'rm -rf -- %q' "$tmp_dir"
  # Expand now because function-local variables are unavailable to an EXIT trap.
  # shellcheck disable=SC2064
  trap "$cleanup_command" EXIT
  repo_dir="$tmp_dir/repo"
  first_artifacts="$tmp_dir/artifacts-1"
  second_artifacts="$tmp_dir/artifacts-2"
  first_all_artifacts="$tmp_dir/artifacts-all-amd64"
  second_all_artifacts="$tmp_dir/artifacts-all-arm64"
  first_source_artifacts="$tmp_dir/artifacts-source-amd64"
  second_source_artifacts="$tmp_dir/artifacts-source-arm64"
  third_artifacts="$tmp_dir/artifacts-3"
  mkdir -p "$repo_dir" "$first_artifacts" "$second_artifacts" "$third_artifacts" \
    "$first_all_artifacts" "$second_all_artifacts" \
    "$first_source_artifacts" "$second_source_artifacts"
  export GNUPGHOME="$tmp_dir/gnupg"
  install -m 700 -d "$GNUPGHOME"
  gpg --batch --pinentry-mode loopback --passphrase '' --quick-generate-key \
    "rsyslog archive self-test <test@example.invalid>" rsa2048 sign 0 >/dev/null 2>&1
  fingerprint="$(secret_key_fingerprint)"

  export PACKAGE_REPOSITORY_ARCHITECTURES="amd64 arm64"
  build_self_test_deb "$first_artifacts" "1.0~daily1" amd64
  build_self_test_deb "$first_artifacts" "1.0~daily1" arm64
  cmd_generate_repo "$first_artifacts" "$repo_dir" "$test_suite" main amd64
  cmd_generate_repo "$first_artifacts" "$repo_dir" "$test_suite" main arm64
  # Profile packages are Architecture: all but arrive from both native builds.
  # Their contents differ deliberately, proving the first immutable pool file
  # stays aligned with the indexes instead of being overwritten by the second.
  build_self_test_deb "$first_all_artifacts" "1.0~daily1" all \
    rsyslog-standard from-amd64
  build_self_test_deb "$second_all_artifacts" "1.0~daily1" all \
    rsyslog-standard from-arm64
  cmd_generate_repo "$first_all_artifacts" "$repo_dir" "$test_suite" main amd64
  cmd_generate_repo "$second_all_artifacts" "$repo_dir" "$test_suite" main arm64
  cmd_verify_repo "file://$repo_dir" "$test_suite" main amd64 \
    "1.0~daily1" "$fingerprint"
  cmd_verify_repo "file://$repo_dir" "$test_suite" main arm64 \
    "1.0~daily1" "$fingerprint"
  xz -dc "$repo_dir/dists/$test_suite/main/binary-amd64/Packages.xz" |
    grep -Fxq 'Architecture: amd64' ||
    die "amd64 package index is missing its native package"
  if xz -dc "$repo_dir/dists/$test_suite/main/binary-amd64/Packages.xz" |
     grep -Fxq 'Architecture: arm64'; then
    die "amd64 package index contains an arm64 package"
  fi
  xz -dc "$repo_dir/dists/$test_suite/main/binary-arm64/Packages.xz" |
    grep -Fxq 'Architecture: arm64' ||
    die "arm64 package index is missing its native package"
  for arch in amd64 arm64; do
    xz -dc "$repo_dir/dists/$test_suite/main/binary-$arch/Packages.xz" |
      grep -Fxq 'Package: rsyslog-standard' ||
      die "$arch package index is missing the all-architecture profile"
  done
  dpkg-deb -c "$repo_dir/pool/main/r/rsyslog/rsyslog-standard_1.0~daily1_all.deb" |
    grep -Fq 'from-amd64' ||
    die "pool did not retain the first all-architecture profile artifact"
  if dpkg-deb -c "$repo_dir/pool/main/r/rsyslog/rsyslog-standard_1.0~daily1_all.deb" |
     grep -Fq 'from-arm64'; then
    die "pool overwrote the first all-architecture profile artifact"
  fi
  # Source artifacts arrive from both native package builds as well.  Their
  # content differs deliberately, which proves we retain one coherent source
  # set instead of replacing files named by the same source package version.
  printf '%s\n' from-amd64 > "$first_source_artifacts/rsyslog_1.0~daily1.orig.tar.gz"
  printf '%s\n' from-arm64 > "$second_source_artifacts/rsyslog_1.0~daily1.orig.tar.gz"
  copy_pool_artifacts "$first_source_artifacts" "$repo_dir/pool/main/r/rsyslog"
  copy_pool_artifacts "$second_source_artifacts" "$repo_dir/pool/main/r/rsyslog"
  grep -Fxq from-amd64 \
    "$repo_dir/pool/main/r/rsyslog/rsyslog_1.0~daily1.orig.tar.gz" ||
    die "pool did not retain the first source artifact"
  if grep -Fxq from-arm64 \
     "$repo_dir/pool/main/r/rsyslog/rsyslog_1.0~daily1.orig.tar.gz"; then
    die "pool overwrote the first source artifact"
  fi
  grep -Fxq 'Architectures: amd64 arm64' \
    "$repo_dir/dists/$test_suite/Release" ||
    die "Release metadata does not advertise both architectures"

  build_self_test_deb "$second_artifacts" "1.0~daily2" amd64
  build_self_test_deb "$second_artifacts" "1.0~daily2" arm64
  cmd_generate_repo "$second_artifacts" "$repo_dir" "$test_suite" main amd64
  cmd_generate_repo "$second_artifacts" "$repo_dir" "$test_suite" main arm64
  cmd_verify_repo "file://$repo_dir" "$test_suite" main amd64 \
    "1.0~daily1" "$fingerprint"
  cmd_verify_repo "file://$repo_dir" "$test_suite" main amd64 \
    "1.0~daily2" "$fingerprint"
  cmd_verify_repo "file://$repo_dir" "$test_suite" main arm64 \
    "1.0~daily1" "$fingerprint"
  cmd_verify_repo "file://$repo_dir" "$test_suite" main arm64 \
    "1.0~daily2" "$fingerprint"

  # The publisher reads the current indexes back through the signed
  # InRelease; they must arrive unchanged.
  # Exercise the same HTTP status and signed-index path used by publishing.
  # Keep the HTTP override inside this subshell; production remains HTTPS-only.
  (
    local server_pid=""
    cleanup_self_test_server() {
      if [ -n "$server_pid" ]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
      fi
    }
    trap cleanup_self_test_server EXIT
    python3 -I - "$repo_dir" "$tmp_dir/http-port" <<'PY' >"$tmp_dir/http-server.log" 2>&1 &
import http.server
import os
import socketserver
import sys

os.chdir(sys.argv[1])
server = socketserver.TCPServer(("127.0.0.1", 0), http.server.SimpleHTTPRequestHandler)
with open(sys.argv[2] + ".tmp", "w") as port_file:
    port_file.write(str(server.server_address[1]))
os.rename(sys.argv[2] + ".tmp", sys.argv[2])
server.serve_forever()
PY
    server_pid=$!
    local deadline=$((SECONDS + 60))
    while [ ! -s "$tmp_dir/http-port" ]; do
      if ! kill -0 "$server_pid" 2>/dev/null || [ "$SECONDS" -ge "$deadline" ]; then
        cat "$tmp_dir/http-server.log" >&2
        die "self-test HTTP server did not become ready"
      fi
      sleep 0.1
    done
    ARCHIVE_FETCH_ALLOW_HTTP=true ARCHIVE_FETCH_RETRIES=0 \
      cmd_fetch_verified_indexes "http://127.0.0.1:$(cat "$tmp_dir/http-port")" \
        "$tmp_dir/fetched" "$test_suite" main "$fingerprint" amd64 arm64
  )
  for rel in main/binary-amd64/Packages.xz main/binary-arm64/Packages.xz \
    main/source/Sources.xz; do
    cmp -s "$repo_dir/dists/$test_suite/$rel" \
      "$tmp_dir/fetched/dists/$test_suite/$rel" ||
      die "fetch-verified-indexes did not reproduce $rel"
  done

  # Valid-Until is opt-in: absent by default, required only on request.
  if ARCHIVE_REQUIRE_VALID_UNTIL=true cmd_verify_repo "file://$repo_dir" \
    "$test_suite" main amd64 "1.0~daily2" "$fingerprint" 2>/dev/null; then
    die "verify-repo accepted an InRelease without Valid-Until"
  fi
  build_self_test_deb "$third_artifacts" "1.0~daily3" amd64
  ARCHIVE_RELEASE_VALID_SECONDS=604800 \
    cmd_generate_repo "$third_artifacts" "$repo_dir" "$test_suite" main amd64
  grep -q '^Valid-Until: ' "$repo_dir/dists/$test_suite/InRelease" ||
    die "ARCHIVE_RELEASE_VALID_SECONDS did not add Valid-Until"
  ARCHIVE_REQUIRE_VALID_UNTIL=true cmd_verify_repo "file://$repo_dir" \
    "$test_suite" main amd64 "1.0~daily3" "$fingerprint"

  rm -rf "$tmp_dir"
  trap - EXIT
  echo "${PACKAGE_DISTRO_LABEL:-Debian} daily stable archive self-test passed."
)

command="${1:-}"
case "$command" in
  version) shift; cmd_version "$@" ;;
  stamp-changelog) shift; cmd_stamp_changelog "$@" ;;
  build-package) shift; cmd_build_package "$@" ;;
  manifest) shift; cmd_manifest "$@" ;;
  published-state) shift; cmd_published_state "$@" ;;
  generate-repo) shift; cmd_generate_repo "$@" ;;
  fetch-verified-indexes) shift; cmd_fetch_verified_indexes "$@" ;;
  verify-repo) shift; cmd_verify_repo "$@" ;;
  self-test) shift; cmd_self_test "$@" ;;
  *) usage; exit 2 ;;
esac
