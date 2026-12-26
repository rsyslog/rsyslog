#!/usr/bin/env bash
# Copyright 2026 Rainer Gerhards and Others
#
# https://github.com/rsyslog/rsyslog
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
# SPDX-License-Identifier: Apache-2.0
#
# Helper for .github/workflows/sister_lib_packages.yml: packages the
# rsyslog project's own libraries (libestr, libfastjson, liblognorm,
# librelp) from their release tags for package archive targets whose
# distribution lacks them.  See .github/SISTER_LIB_PACKAGES.md.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
SPEC_DIR="${SISTER_LIB_SPEC_DIR:-$REPO_ROOT/packaging/rpm/archive-libs}"

# Build order: a library only depends on libraries listed before it
# (must follow .github/package-build-graph.yml, see tests/package-build-graph.sh).
ALL_LIBRARIES="libestr libfastjson liblognorm librelp"

usage() {
  cat >&2 <<'EOF'
usage: sister-lib-packages.sh <command> [args]

  target-config <target>
      Print the target's settings as shell assignments (libraries,
      archive prefix, Mock config template, repository architectures).
  latest-version <library>
      Print the highest vX.Y.Z release tag of the library, without "v".
  package-name <target> <library>
      Print the binary package name the target uses for the library.
  plan <target> <repo-dir> <requested> <force>
      Print "library=version[-release]" for each library that must be
      built.  <requested> is empty (latest release of each target library)
      or a space-separated list of library[=version[-release]].  The
      package release defaults to 1; give a higher one to rebuild a
      version that is already published.  Libraries whose package version
      (and release, when given) is already in the verified metadata below
      <repo-dir> are skipped unless <force> is true (build-only runs).
  fetch-source <library> <version> <out-dir>
      Put <tarball-name>-<version>.tar.gz into <out-dir>: the release asset
      when it exists (checked against its .sha256 asset), otherwise a
      "make dist" tarball generated from the release tag.
  build <target> <arch> <sources-dir> <artifact-dir> <build-log> <dep-repo-url> <library=version[-release]>...
      Build source and binary RPMs with Mock in dependency order (run
      inside an EL container with mock installed).  <dep-repo-url> is the
      target's public library repository for build dependencies that are
      not part of this build, or "-" when the prefix is still empty.
EOF
}

die() {
  printf 'error: %s\n' "$*" >&2
  exit 1
}

cmd_target_config() {
  local target="$1"
  case "$target" in
    el-8)
      # EL8 lacks libfastjson, liblognorm and librelp (no -devel either),
      # and its libestr 0.1.10 is older than the legacy rsyslog spec's
      # runtime requirement.  Package names follow the old Adiscon EL8 repo.
      cat <<'EOF'
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp"
TARGET_PREFIX="rpm/libs/el/8"
TARGET_DISTRO_NAME="Enterprise Linux 8"
TARGET_MOCK_TEMPLATE="alma+epel-8-@ARCH@"
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".el8"
EOF
      ;;
    amazonlinux-2023)
      # Amazon Linux 2023 ships libestr, libfastjson and liblognorm, but no
      # librelp.
      cat <<'EOF'
TARGET_LIBRARIES="librelp"
TARGET_PREFIX="rpm/libs/amazonlinux/2023"
TARGET_DISTRO_NAME="Amazon Linux 2023"
TARGET_MOCK_TEMPLATE="amazonlinux-2023-@ARCH@"
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".amzn2023"
EOF
      ;;
    *) die "unknown target: $target" ;;
  esac
}

load_target() {
  eval "$(cmd_target_config "$1")"
}

# <spec basename> for a library on a target.
spec_name() {
  local target="$1" library="$2"
  case "$target:$library" in
    el-8:libfastjson) echo libfastjson4 ;;
    el-8:liblognorm) echo liblognorm5 ;;
    *:libestr | *:libfastjson | *:liblognorm | *:librelp) echo "$library" ;;
    *) die "unknown library: $library" ;;
  esac
}

cmd_package_name() {
  spec_name "$1" "$2"
}

valid_library() {
  case " $ALL_LIBRARIES " in
    *" $1 "*) return 0 ;;
  esac
  return 1
}

valid_version() {
  [[ "$1" =~ ^[0-9]+(\.[0-9]+){1,3}$ ]]
}

valid_release() {
  [[ "$1" =~ ^[1-9][0-9]{0,3}$ ]]
}

cmd_latest_version() {
  local library="$1" version
  valid_library "$library" || die "unknown library: $library"
  version="$(
    git ls-remote --tags --refs "https://github.com/rsyslog/$library.git" 'v*' |
      awk '{ sub("refs/tags/v", "", $2); print $2 }' |
      grep -E '^[0-9]+(\.[0-9]+){1,3}$' | sort -V | tail -n 1
  )"
  [ -n "$version" ] || die "no release tag found for $library"
  printf '%s\n' "$version"
}

# Print "name version release" of every package in the primary metadata of
# <repo-dir>/<subdir>.  fetch-verified-metadata of rpm-daily-stable.sh has
# already checked the files against the signed repomd.xml.
published_packages() {
  local repo_dir="$1" subdir="$2"
  [ -f "$repo_dir/$subdir/repodata/repomd.xml" ] || return 0
  python3 -I - "$repo_dir/$subdir/repodata" <<'PY'
import gzip
import pathlib
import sys
import xml.etree.ElementTree as ET

repodata = pathlib.Path(sys.argv[1])
ns = {"repo": "http://linux.duke.edu/metadata/repo"}
common = "{http://linux.duke.edu/metadata/common}"
repomd = ET.parse(repodata / "repomd.xml").getroot()
location = repomd.find("repo:data[@type='primary']/repo:location", ns)
if location is None:
    raise SystemExit("primary metadata missing from repomd.xml")
primary = repodata / pathlib.PurePosixPath(location.get("href")).name
with gzip.open(primary, "rb") as stream:
    for _, element in ET.iterparse(stream, events=("end",)):
        if element.tag != common + "package":
            continue
        version = element.find(common + "version")
        print(element.findtext(common + "name"), version.get("ver"), version.get("rel"))
        element.clear()
PY
}

cmd_plan() {
  local target="$1" repo_dir="$2" requested="$3" force="$4"
  local entry library version release package published subdir missing
  local -A wanted=()
  load_target "$target"
  if [ -z "$requested" ]; then
    requested="$TARGET_LIBRARIES"
  fi
  for entry in $requested; do
    library="${entry%%=*}"
    case " $TARGET_LIBRARIES " in
      *" $library "*) ;;
      *) die "$library is not packaged for $target (target libraries: $TARGET_LIBRARIES)" ;;
    esac
    version=""
    [ "$entry" = "$library" ] || version="${entry#*=}"
    wanted[$library]="$version"
  done

  published="$(
    for subdir in $TARGET_ARCHITECTURES; do
      published_packages "$repo_dir" "$subdir" | sed "s/^/$subdir /"
    done
  )"
  # Keep the dependency order whatever order the request used.
  for library in $ALL_LIBRARIES; do
    [ -n "${wanted[$library]+set}" ] || continue
    version="${wanted[$library]}"
    release=""
    case "$version" in
      *-*) release="${version#*-}"; version="${version%%-*}" ;;
    esac
    [ -n "$version" ] || version="$(cmd_latest_version "$library")"
    valid_version "$version" || die "invalid version for $library: $version"
    [ -z "$release" ] || valid_release "$release" ||
      die "invalid package release for $library: $release"
    package="$(spec_name "$target" "$library")"
    if [ "$force" != true ]; then
      missing=false
      for subdir in $TARGET_ARCHITECTURES; do
        awk -v s="$subdir" -v p="$package" -v v="$version" -v r="$release" '
          $1 == s && $2 == p && $3 == v &&
            (r == "" || index($4, r ".") == 1) { found = 1 }
          END { exit !found }' <<< "$published" || missing=true
      done
      if [ "$missing" = false ]; then
        echo "$package $version${release:+-$release} is already published for $target; skipping" >&2
        continue
      fi
    fi
    printf '%s=%s%s\n' "$library" "$version" "${release:+-$release}"
  done
}

cmd_fetch_source() {
  local library="$1" version="$2" out_dir="$3"
  local base="https://github.com/rsyslog/$library/releases/download/v$version"
  local tarball="$library-$version.tar.gz" work expected actual rc
  valid_library "$library" || die "unknown library: $library"
  valid_version "$version" || die "invalid version: $version"
  mkdir -p "$out_dir"
  work="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$work'" RETURN

  rc=0
  curl -fsSL --retry 3 -o "$work/$tarball.sha256" "$base/$tarball.sha256" || rc=$?
  if [ "$rc" -eq 0 ]; then
    curl -fsSL --retry 3 -o "$work/$tarball" "$base/$tarball"
    expected="$(awk 'NR == 1 { print $1 }' "$work/$tarball.sha256")"
    actual="$(sha256sum "$work/$tarball" | awk '{ print $1 }')"
    [[ "$expected" =~ ^[0-9a-f]{64}$ ]] || die "malformed $tarball.sha256"
    [ "$expected" = "$actual" ] || die "$tarball does not match its release .sha256"
    echo "Using release asset $tarball (sha256 $actual)" >&2
    mv "$work/$tarball" "$out_dir/$tarball"
    return 0
  fi

  # No checksummed release asset (libestr has none): build the dist
  # tarball from the signed-off release tag itself.
  echo "No checksummed release asset for $library $version; running make dist from tag v$version" >&2
  git clone --quiet --depth 1 --branch "v$version" \
    "https://github.com/rsyslog/$library.git" "$work/src"
  (
    cd "$work/src"
    if [ -x autogen.sh ]; then
      NOCONFIGURE=1 ./autogen.sh
    else
      autoreconf -fi
    fi
    ./configure --quiet
    make --quiet dist
  )
  [ -f "$work/src/$tarball" ] || die "make dist did not produce $tarball"
  echo "Generated $tarball from tag v$version (sha256 $(sha256sum "$work/src/$tarball" | awk '{ print $1 }'))" >&2
  mv "$work/src/$tarball" "$out_dir/$tarball"
}

# Mock configuration: the target template plus, when the target's library
# prefix already has packages, that repository with signature checks for
# build dependencies built in earlier runs.
write_mock_config() {
  local template="$1" dep_repo_url="$2" arch="$3" config="$4"
  {
    printf "include('%s.cfg')\n" "$template"
    if [ "$dep_repo_url" != - ]; then
      cat <<EOF
config_opts['dnf.conf'] += """
[rsyslog-own-libraries]
name=rsyslog project libraries
baseurl=$dep_repo_url/$arch
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=$dep_repo_url/rsyslog-archive-keyring.asc
"""
EOF
    fi
  } > "$config"
}

cmd_build() {
  local target="$1" arch="$2" sources_dir="$3" artifact_dir="$4" build_log="$5"
  local dep_repo_url="$6"
  shift 6
  local entry library version release spec srpm_dir config work chain_dir rc
  local srpms=()
  [ "$#" -gt 0 ] || die "nothing to build"
  load_target "$target"
  command -v mock >/dev/null || die "mock is not installed"

  rm -rf "$artifact_dir"
  mkdir -p "$artifact_dir/srpm" "$artifact_dir/rpms" "$(dirname "$build_log")"
  : > "$build_log"
  work="$(mktemp -d)"
  config="$work/sister-libs-$target-$arch.cfg"
  write_mock_config "${TARGET_MOCK_TEMPLATE//@ARCH@/$arch}" \
    "$dep_repo_url" "$arch" "$config"

  for entry in "$@"; do
    library="${entry%%=*}"
    version="${entry#*=}"
    release=1
    case "$version" in
      *-*) release="${version#*-}"; version="${version%%-*}" ;;
    esac
    valid_library "$library" || die "unknown library: $library"
    valid_version "$version" || die "invalid version for $library: $version"
    valid_release "$release" || die "invalid package release for $library: $release"
    spec="$(spec_name "$target" "$library")"
    srpm_dir="$work/srpm-$library"
    mkdir -p "$srpm_dir" "$work/sources-$library"
    cp "$sources_dir/$library-$version.tar.gz" "$work/sources-$library/"
    # Mock also reads the spec outside the build root, where --define
    # does not reach, so version and release go into the spec copy itself.
    {
      printf '%%global upstream_version %s\n' "$version"
      printf '%%global pkg_release %s\n' "$release"
      cat "$SPEC_DIR/$spec.spec"
    } > "$work/$spec.spec"
    set +e
    mock -r "$config" --buildsrpm \
      --spec "$work/$spec.spec" \
      --sources "$work/sources-$library" \
      --resultdir "$srpm_dir" >> "$build_log" 2>&1
    rc=$?
    set -e
    [ "$rc" -eq 0 ] || { tail -n 50 "$build_log" >&2; return "$rc"; }
    srpms+=("$(find "$srpm_dir" -maxdepth 1 -name '*.src.rpm' -print -quit)")
  done

  # One chain build: later libraries build against the RPMs of earlier
  # ones from this run (Mock's local chain repository).
  chain_dir="$work/chain"
  set +e
  mock -r "$config" --chain --localrepo="$chain_dir" "${srpms[@]}" \
    >> "$build_log" 2>&1
  rc=$?
  set -e
  [ "$rc" -eq 0 ] || {
    find "$chain_dir" -name build.log -exec sh -c 'echo "== $1"; tail -n 80 "$1"' sh {} \; >&2 || true
    return "$rc"
  }

  cp "${srpms[@]}" "$artifact_dir/srpm/"
  find "$chain_dir/results" -type f -name '*.rpm' ! -name '*.src.rpm' \
    -exec cp {} "$artifact_dir/rpms/" \;
  for entry in "$@"; do
    library="${entry%%=*}"
    version="${entry#*=}"
    release=1
    case "$version" in
      *-*) release="${version#*-}"; version="${version%%-*}" ;;
    esac
    spec="$(spec_name "$target" "$library")"
    [ -n "$(find "$artifact_dir/rpms" -maxdepth 1 \
      -name "$spec-$version-$release${TARGET_DIST_TAG}.$arch.rpm" -print -quit)" ] ||
      die "Mock did not produce $spec $version-$release for $arch"
  done
  cp "$build_log" "$artifact_dir/build.log"
  mkdir -p "$artifact_dir/specs"
  for entry in "$@"; do
    cp "$work/$(spec_name "$target" "${entry%%=*}").spec" "$artifact_dir/specs/"
  done
  rm -rf "$work"
}

command="${1:-}"
[ -n "$command" ] || { usage; exit 2; }
shift
case "$command" in
  target-config) [ "$#" -eq 1 ] || { usage; exit 2; }; cmd_target_config "$@" ;;
  latest-version) [ "$#" -eq 1 ] || { usage; exit 2; }; cmd_latest_version "$@" ;;
  package-name) [ "$#" -eq 2 ] || { usage; exit 2; }; cmd_package_name "$@" ;;
  plan) [ "$#" -eq 4 ] || { usage; exit 2; }; cmd_plan "$@" ;;
  fetch-source) [ "$#" -eq 3 ] || { usage; exit 2; }; cmd_fetch_source "$@" ;;
  build) [ "$#" -ge 7 ] || { usage; exit 2; }; cmd_build "$@" ;;
  *) usage; exit 2 ;;
esac
