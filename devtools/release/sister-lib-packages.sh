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
ALL_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
# Libraries released as a tag only, without a GitHub release that carries
# the dist tarball and its .sha256.  Every other library is released with
# both assets, and a tag of it counts as released only once they exist.
TAG_ONLY_LIBRARIES="libestr liblogging"

usage() {
  cat >&2 <<'EOF'
usage: sister-lib-packages.sh <command> [args]

  target-config <target>
      Print the target's settings as shell assignments (libraries,
      archive prefix, build mode and image, Mock config template,
      repository architectures, dist tag, release prefix).
  latest-version <library>
      Print the highest released vX.Y.Z tag of the library, without "v".
      For a library with release assets, a tag counts only once its
      release carries the tarball's .sha256 (the tag is usually pushed
      before the assets are uploaded).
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
      (checked against its .sha256 asset), or for a tag-only library a
      "make dist" tarball generated from the release tag.  With
      LIBRARY_SOURCE_REF set (build-only tests; refused unless
      LIBRARY_SOURCE_PUBLISH is false), a "make dist" tarball of that git
      branch or tag instead, for the libraries named in
      LIBRARY_SOURCE_LIBRARIES.
  build <target> <arch> <sources-dir> <artifact-dir> <build-log> <dep-repo-url> <library=version[-release]>...
      Build source and binary RPMs in dependency order, inside
      TARGET_BUILD_IMAGE: with Mock (TARGET_BUILD_MODE=mock, an EL
      container with mock installed) or with rpmbuild in the target's own
      container (TARGET_BUILD_MODE=container), installing each library
      before the next one builds.  <dep-repo-url> is the
      target's public library repository for build dependencies that are
      not part of this build, or "-" when the prefix is still empty.
      The packages land in <artifact-dir>/srpm and /rpms unfiltered.
  collect <target> <arch> <raw-dir> <artifact-dir> <library=version[-release]>...
      On the runner host, outside the build container: copy from the
      build's raw output only the packages these entries produce, after
      checking each package header (name, version, release, arch, source
      RPM), and write the spec copies again from the checkout.
EOF
}

die() {
  printf 'error: %s\n' "$*" >&2
  exit 1
}

cmd_target_config() {
  local target="$1"
  # Common settings.  TARGET_RELEASE_PREFIX goes in front of the package
  # release: our package must sort above the distribution's when both
  # package the same upstream version (libestr 0.1.11 everywhere), so
  # targets that ship the libraries use release 100.<n> (distribution
  # releases there are below 20).
  case "$target" in
    el-8)
      # EL8 lacks libfastjson, liblognorm and librelp (no -devel either),
      # and its libestr 0.1.10 is older than the legacy rsyslog spec's
      # runtime requirement.  Package names follow the old Adiscon EL8 repo.
      cat <<'EOF'
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
TARGET_PREFIX="rpm/libs/el/8"
TARGET_DISTRO_NAME="Enterprise Linux 8"
TARGET_BUILD_MODE="mock"
TARGET_BUILD_IMAGE="quay.io/rockylinux/rockylinux:10"
TARGET_MOCK_TEMPLATE="alma+epel-8-@ARCH@"
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".el8"
TARGET_RELEASE_PREFIX=""
EOF
      ;;
    el-9 | el-10)
      # The legacy rsyslog spec requires the distribution's package names
      # on EL9 and newer (CRB ships libestr, libfastjson, liblognorm and
      # librelp); ours replace them as newer packages.
      local v="${target#el-}"
      cat <<EOF
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
TARGET_PREFIX="rpm/libs/el/$v"
TARGET_DISTRO_NAME="Enterprise Linux $v"
TARGET_BUILD_MODE="mock"
TARGET_BUILD_IMAGE="quay.io/rockylinux/rockylinux:10"
TARGET_MOCK_TEMPLATE="alma+epel-$v-@ARCH@"
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".el$v"
TARGET_RELEASE_PREFIX="100."
EOF
      ;;
    fedora-44 | fedora-45)
      local v="${target#fedora-}"
      cat <<EOF
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
TARGET_PREFIX="rpm/libs/fedora/$v"
TARGET_DISTRO_NAME="Fedora $v"
TARGET_BUILD_MODE="container"
TARGET_BUILD_IMAGE="fedora:$v"
TARGET_MOCK_TEMPLATE=""
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".fc$v"
TARGET_RELEASE_PREFIX="100."
EOF
      ;;
    amazonlinux-2023)
      # Amazon Linux 2023 ships libestr, libfastjson and liblognorm, but no
      # librelp.  librelp 2.0.1 was first published with release 1, before
      # the release prefix; the plan does not count that build, so the next
      # publication replaces it with 100.1.
      cat <<'EOF'
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
TARGET_PREFIX="rpm/libs/amazonlinux/2023"
TARGET_DISTRO_NAME="Amazon Linux 2023"
TARGET_BUILD_MODE="container"
TARGET_BUILD_IMAGE="amazonlinux:2023"
TARGET_MOCK_TEMPLATE=""
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".amzn2023"
TARGET_RELEASE_PREFIX="100."
EOF
      ;;
    opensuse-leap-16.0 | opensuse-leap-16.1)
      # openSUSE names: the shared library package carries the soname
      # (libestr0, libfastjson4, liblognorm5, librelp0, liblogging0), the
      # specs are in suse/.  Leap releases are 160000.<n> (16.0) and
      # 160100.<n> (16.1), so ours start at 200000.
      local v="${target#opensuse-leap-}"
      cat <<EOF
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
TARGET_PREFIX="rpm/libs/opensuse/leap/$v"
TARGET_DISTRO_NAME="openSUSE Leap $v"
TARGET_BUILD_MODE="zypper"
TARGET_BUILD_IMAGE="opensuse/leap:$v"
TARGET_MOCK_TEMPLATE=""
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".lp${v//./}"
TARGET_RELEASE_PREFIX="200000."
TARGET_SPEC_SUBDIR="suse"
EOF
      ;;
    sles-15.7)
      # SLES 15 SP7, built in the free SLE BCI image (its SLE_BCI
      # repository is a subset of SLES).  The openSUSE specs and names
      # apply; SLES 15 SP7 releases are 150700.<n>, so ours start at
      # 200000.
      cat <<'EOF'
TARGET_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"
TARGET_PREFIX="rpm/libs/sles/15.7"
TARGET_DISTRO_NAME="SUSE Linux Enterprise Server 15 SP7"
TARGET_BUILD_MODE="zypper"
TARGET_BUILD_IMAGE="registry.suse.com/bci/bci-base:15.7"
TARGET_MOCK_TEMPLATE=""
TARGET_ARCHITECTURES="x86_64 aarch64"
TARGET_DIST_TAG=".sles157"
TARGET_RELEASE_PREFIX="200000."
TARGET_SPEC_SUBDIR="suse"
EOF
      ;;
    *) die "unknown target: $target" ;;
  esac
}

load_target() {
  TARGET_SPEC_SUBDIR=""
  eval "$(cmd_target_config "$1")"
}

# The checked-in spec of <spec basename> for the loaded target.
spec_path() {
  printf '%s\n' "$SPEC_DIR${TARGET_SPEC_SUBDIR:+/$TARGET_SPEC_SUBDIR}/$1.spec"
}

# <spec basename> for a library on a target.
spec_name() {
  local target="$1" library="$2"
  case "$target:$library" in
    el-8:libfastjson) echo libfastjson4 ;;
    el-8:liblognorm) echo liblognorm5 ;;
    *:libestr | *:libfastjson | *:liblognorm | *:librelp | *:liblogging) echo "$library" ;;
    *) die "unknown library: $library" ;;
  esac
}

# The package with the shared library (what rsyslog needs at run time).
cmd_package_name() {
  local target="$1" library="$2"
  case "$target:$library" in
    opensuse-*:libestr | sles-*:libestr) echo libestr0 ;;
    opensuse-*:libfastjson | sles-*:libfastjson) echo libfastjson4 ;;
    opensuse-*:liblognorm | sles-*:liblognorm) echo liblognorm5 ;;
    opensuse-*:librelp | sles-*:librelp) echo librelp0 ;;
    opensuse-*:liblogging | sles-*:liblogging) echo liblogging0 ;;
    *) spec_name "$target" "$library" ;;
  esac
}

# Every binary package a library build publishes, one per line (what the
# install check installs).
cmd_install_names() {
  local target="$1" library="$2" spec
  load_target "$target"
  spec="$(spec_name "$target" "$library")"
  spec_packages "$spec"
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

tag_only_library() {
  case " $TAG_ONLY_LIBRARIES " in
    *" $1 "*) return 0 ;;
  esac
  return 1
}

release_asset_base() {
  printf 'https://github.com/rsyslog/%s/releases/download/v%s\n' "$1" "$2"
}

cmd_latest_version() {
  local library="$1" version tags
  valid_library "$library" || die "unknown library: $library"
  tags="$(
    git ls-remote --tags --refs "https://github.com/rsyslog/$library.git" 'v*' |
      awk '{ sub("refs/tags/v", "", $2); print $2 }' |
      grep -E '^[0-9]+(\.[0-9]+){1,3}$' | sort -rV
  )" || true
  [ -n "$tags" ] || die "no release tag found for $library"
  if tag_only_library "$library"; then
    printf '%s\n' "${tags%%$'\n'*}"
    return 0
  fi
  # Newest tag whose release already carries the checksummed tarball; a
  # newer tag without it is a release in progress and is picked up by a
  # later check.
  while IFS= read -r version; do
    if curl -fsSL --retry 3 -o /dev/null \
      "$(release_asset_base "$library" "$version")/$library-$version.tar.gz.sha256"; then
      printf '%s\n' "$version"
      return 0
    fi
    echo "$library v$version is tagged but not released yet (no published GitHub release with $library-$version.tar.gz.sha256); waiting for it" >&2
  done <<<"$tags"
  die "no release with assets found for $library"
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
    package="$(cmd_package_name "$target" "$library")"
    if [ "$force" != true ]; then
      missing=false
      for subdir in $TARGET_ARCHITECTURES; do
        # Without an explicit release only a package with the target's
        # release prefix counts: an older build without it (Amazon Linux
        # librelp 2.0.1-1) is rebuilt as 100.1, which sorts above it.
        awk -v s="$subdir" -v p="$package" -v v="$version" \
          -v r="${release:+$TARGET_RELEASE_PREFIX$release}" \
          -v pre="$TARGET_RELEASE_PREFIX" '
          $1 == s && $2 == p && $3 == v &&
            (r != "" ? index($4, r ".") == 1 :
              (pre == "" || index($4, pre) == 1)) { found = 1 }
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
  local base tarball="$library-$version.tar.gz" work expected actual rc
  valid_library "$library" || die "unknown library: $library"
  valid_version "$version" || die "invalid version: $version"
  base="$(release_asset_base "$library" "$version")"
  mkdir -p "$out_dir"
  work="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$work'" RETURN

  local ref="v$version" requested_names
  if [ -n "${LIBRARY_SOURCE_REF:-}" ] && [ -z "${LIBRARY_SOURCE_LIBRARIES:-}" ]; then
    die "LIBRARY_SOURCE_REF needs the libraries it applies to (libraries input)"
  fi
  # The source ref applies only to the libraries the run asked for by
  # name (LIBRARY_SOURCE_LIBRARIES, the libraries input); the others of
  # the build list come from their releases as usual.
  requested_names=" $(printf '%s\n' ${LIBRARY_SOURCE_LIBRARIES:-} | sed 's/=.*//' | tr '\n' ' ') "
  if [ -n "${LIBRARY_SOURCE_REF:-}" ] && [[ "$requested_names" == *" $library "* ]]; then
    [ "${LIBRARY_SOURCE_PUBLISH:-}" = false ] ||
      die "LIBRARY_SOURCE_REF is for build-only runs; it is refused when publishing"
    [[ "$LIBRARY_SOURCE_REF" =~ ^[A-Za-z0-9][A-Za-z0-9._/-]{0,99}$ ]] ||
      die "invalid LIBRARY_SOURCE_REF: $LIBRARY_SOURCE_REF"
    ref="$LIBRARY_SOURCE_REF"
    echo "Build-only test: $library from $ref instead of release $version" >&2
    rc=1
  else
    rc=0
    curl -fsSL --retry 3 -o "$work/$tarball.sha256" "$base/$tarball.sha256" || rc=$?
  fi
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

  # Only a tag-only library may be built from the tag: for every other
  # library the published package must contain the released tarball.
  [ "$ref" != "v$version" ] || tag_only_library "$library" ||
    die "$library $version has no checksummed release asset (yet)"
  # No checksummed release asset (libestr has none): build the dist
  # tarball from the signed-off release tag itself.
  echo "No checksummed release asset for $library $version; running make dist from $ref" >&2
  git clone --quiet --depth 1 --branch "$ref" \
    "https://github.com/rsyslog/$library.git" "$work/src"
  (
    cd "$work/src"
    if [ -x autogen.sh ]; then
      NOCONFIGURE=1 ./autogen.sh
    else
      autoreconf -fi
    fi
    # liblogging would need rst2man for its man pages; the packages
    # build without them.
    if [ "$library" = liblogging ]; then
      ./configure --quiet --disable-man-pages
    else
      ./configure --quiet
    fi
    make --quiet dist
  )
  [ -f "$work/src/$tarball" ] || die "make dist did not produce $tarball (version of $ref differs?)"
  echo "Generated $tarball from $ref (sha256 $(sha256sum "$work/src/$tarball" | awk '{ print $1 }'))" >&2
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

# Container and zypper mode: the target's own library repository for
# build dependencies that are not part of this build.  Its key is the one
# the workflow checked against the pinned fingerprint (/archive-key), never
# one fetched from the repository at build time.
write_dnf_repo() {
  local dep_repo_url="$1" file="$2"
  local key=/archive-key/rsyslog-archive-keyring.asc
  [ -s "$key" ] || die "the checked library repository key $key is missing"
  rpm --import "$key" || die "cannot import $key"
  cat > "$file" <<EOF
[rsyslog-own-libraries]
name=rsyslog project libraries
baseurl=$dep_repo_url/\$basearch
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=file://$key
EOF
}

# Split "library=version[-release]" into the globals entry_library,
# entry_version and entry_release (default 1).
parse_entry() {
  entry_library="${1%%=*}"
  entry_version="${1#*=}"
  entry_release=1
  case "$entry_version" in
    *-*) entry_release="${entry_version#*-}"; entry_version="${entry_version%%-*}" ;;
  esac
  valid_library "$entry_library" || die "unknown library: $entry_library"
  valid_version "$entry_version" ||
    die "invalid version for $entry_library: $entry_version"
  valid_release "$entry_release" ||
    die "invalid package release for $entry_library: $entry_release"
}

# cmd_collect: runs on the runner host, outside the build container, and
# copies from the build's raw output (written by code from the release
# tarballs, so not trusted to pick what is published) to the artifact
# directory that is later signed.
# The spec as built: version and release of the current entry (set by
# parse_entry) in front of the checked-in spec.
write_spec() {
  printf '%%global upstream_version %s\n' "$entry_version"
  printf '%%global pkg_release %s%s\n' "$TARGET_RELEASE_PREFIX" "$entry_release"
  cat "$(spec_path "$1")"
}

cmd_collect() {
  local target="$1" arch="$2" raw_dir="$3" artifact_dir="$4"
  shift 4
  local entry spec
  [ "$#" -gt 0 ] || die "nothing to collect"
  command -v rpm >/dev/null || die "rpm is not installed"
  load_target "$target"
  [ ! -e "$artifact_dir" ] || die "$artifact_dir already exists"
  mkdir -p "$artifact_dir/srpm" "$artifact_dir/rpms" "$artifact_dir/specs"
  collect_built "$target" "$arch" "$raw_dir/srpm" "$raw_dir/rpms" \
    "$artifact_dir" "$@"
  local runtime
  for entry in "$@"; do
    parse_entry "$entry"
    spec="$(spec_name "$target" "$entry_library")"
    runtime="$(cmd_package_name "$target" "$entry_library")"
    [ -n "$(find "$artifact_dir/rpms" -maxdepth 1 \
      -name "$runtime-$entry_version-$TARGET_RELEASE_PREFIX$entry_release${TARGET_DIST_TAG}.$arch.rpm" \
      -print -quit)" ] ||
      die "the build did not produce $runtime $entry_version-$TARGET_RELEASE_PREFIX$entry_release for $arch"
    [ -n "$(find "$artifact_dir/srpm" -maxdepth 1 \
      -name "$spec-$entry_version-$TARGET_RELEASE_PREFIX$entry_release${TARGET_DIST_TAG}.src.rpm" \
      -print -quit)" ] ||
      die "the build did not produce the $spec $entry_version source RPM"
  done
  # The spec copies are written again from the checkout, not taken from
  # the build.
  for entry in "$@"; do
    parse_entry "$entry"
    spec="$(spec_name "$target" "$entry_library")"
    write_spec "$spec" > "$artifact_dir/specs/$spec.spec"
  done
  if [ -f "$raw_dir/build.log" ] && [ ! -L "$raw_dir/build.log" ]; then
    cp "$raw_dir/build.log" "$artifact_dir/build.log"
  fi
}

# The binary package names a checked-in spec declares (one per line):
# the main package (if it has a %files section), each "%package <suffix>"
# sub-package and each "%package -n <name>" whose name starts with the
# spec's own (libestr0).  Debuginfo and debugsource packages are not
# published.
spec_packages() {
  local spec="$1" file sub name
  file="$(spec_path "$spec")"
  if grep -q '^%files[[:space:]]*$' "$file"; then
    printf '%s\n' "$spec"
  fi
  while IFS= read -r sub; do
    case "$sub" in
      debuginfo | debugsource | *-debuginfo | *-debugsource)
        die "$spec.spec: debug package names are not published" ;;
    esac
    printf '%s\n' "$spec-$sub"
  done < <(sed -n 's/^%package[[:space:]]\+\([A-Za-z0-9_+.-]\+\)[[:space:]]*$/\1/p' "$file")
  while IFS= read -r name; do
    case "$name" in
      "$spec"*-debuginfo | "$spec"*-debugsource)
        die "$spec.spec: debug package names are not published" ;;
      "$spec"*) printf '%s\n' "$name" ;;
      *) die "$spec.spec: package $name does not start with $spec" ;;
    esac
  done < <(sed -n 's/^%package[[:space:]]\+-n[[:space:]]\+\([A-Za-z0-9_+.-]\+\)[[:space:]]*$/\1/p' "$file")
}

# Copy only the packages that the requested builds may produce: for each
# entry, the spec's own and sub-package RPMs of exactly that version and
# release (and the dist tag of the target).  Anything else the build left in
# its output directories is ignored, so it can never reach signing and the
# archive.
collect_built() {
  local target="$1" arch="$2" srpm_root="$3" rpm_root="$4" artifact_dir="$5"
  shift 5
  local entry spec evr file base header allowed
  for entry in "$@"; do
    parse_entry "$entry"
    spec="$(spec_name "$target" "$entry_library")"
    evr="$entry_version-$TARGET_RELEASE_PREFIX$entry_release$TARGET_DIST_TAG"
    allowed="$(spec_packages "$spec" | tr "\n" " ")"
    while IFS= read -r -d '' file; do
      base="${file##*/}"
      [ "$base" = "$spec-$evr.src.rpm" ] || continue
      header="$(rpm -qp --nosignature \
        --qf '%{NAME}-%{VERSION}-%{RELEASE}.src.rpm %{SOURCERPM}' "$file")" ||
        die "cannot read the package header of $base"
      # A source package has no SOURCERPM of its own.
      [ "$header" = "$base (none)" ] ||
        die "package header of $base does not match ($header)"
      cp "$file" "$artifact_dir/srpm/"
    done < <(find "$srpm_root" -type f -name '*.src.rpm' -print0)
    while IFS= read -r -d '' file; do
      base="${file##*/}"
      case "$base" in
        *.src.rpm) continue ;;
        *-"$evr".*.rpm) ;;
        *) continue ;;
      esac
      # Only the package names the checked-in spec declares.
      case " $allowed " in
        *" ${base%-"$evr".*.rpm} "*) ;;
        *) continue ;;
      esac
      case "${base%.rpm}" in
        *."$arch" | *.noarch) ;;
        *) continue ;;
      esac
      # The file name is only a name: the package header must say the
      # same, and the package must come from this entry's source RPM.
      header="$(rpm -qp --nosignature \
        --qf '%{NAME}-%{VERSION}-%{RELEASE}.%{ARCH}.rpm %{SOURCERPM}' "$file")" ||
        die "cannot read the package header of $base"
      [ "$header" = "$base $spec-$evr.src.rpm" ] ||
        die "package header of $base does not match ($header)"
      cp "$file" "$artifact_dir/rpms/"
    done < <(find "$rpm_root" -type f -name '*.rpm' -print0)
  done
}

cmd_build() {
  local target="$1" arch="$2" sources_dir="$3" artifact_dir="$4" build_log="$5"
  local dep_repo_url="$6"
  shift 6
  local entry spec srpm_dir config work chain_dir rc built
  local entry_library entry_version entry_release
  local srpms=() buildreqs=()
  [ "$#" -gt 0 ] || die "nothing to build"
  load_target "$target"
  case "$TARGET_BUILD_MODE" in
    mock) command -v mock >/dev/null || die "mock is not installed" ;;
    container)
      command -v rpmbuild >/dev/null || die "rpmbuild is not installed"
      command -v dnf >/dev/null || die "dnf is not installed"
      ;;
    zypper)
      command -v rpmbuild >/dev/null || die "rpmbuild is not installed"
      command -v rpmspec >/dev/null || die "rpmspec is not installed"
      command -v zypper >/dev/null || die "zypper is not installed"
      ;;
    *) die "unknown build mode: $TARGET_BUILD_MODE" ;;
  esac

  rm -rf "$artifact_dir"
  mkdir -p "$artifact_dir/srpm" "$artifact_dir/rpms" "$(dirname "$build_log")"
  : > "$build_log"
  work="$(mktemp -d)"
  if [ "$TARGET_BUILD_MODE" = mock ]; then
    config="$work/sister-libs-$target-$arch.cfg"
    write_mock_config "${TARGET_MOCK_TEMPLATE//@ARCH@/$arch}" \
      "$dep_repo_url" "$arch" "$config"
  elif [ "$dep_repo_url" != - ] && [ "$TARGET_BUILD_MODE" = zypper ]; then
    write_dnf_repo "$dep_repo_url" /etc/zypp/repos.d/rsyslog-own-libraries.repo
    zypper -n refresh rsyslog-own-libraries >> "$build_log" 2>&1 ||
      die "cannot refresh the library repository $dep_repo_url"
  elif [ "$dep_repo_url" != - ]; then
    write_dnf_repo "$dep_repo_url" /etc/yum.repos.d/rsyslog-own-libraries.repo
  fi

  for entry in "$@"; do
    parse_entry "$entry"
    spec="$(spec_name "$target" "$entry_library")"
    srpm_dir="$work/srpm-$entry_library"
    mkdir -p "$srpm_dir" "$work/sources-$entry_library"
    cp "$sources_dir/$entry_library-$entry_version.tar.gz" \
      "$work/sources-$entry_library/"
    # Mock also reads the spec outside the build root, where --define
    # does not reach, so version and release go into the spec copy itself.
    write_spec "$spec" > "$work/$spec.spec"

    if [ "$TARGET_BUILD_MODE" = container ]; then
      # Build in the target's own container, then install the result so
      # that later libraries build against it (the order is the build
      # graph's, see ALL_LIBRARIES).
      set +e
      {
        dnf -y builddep "$work/$spec.spec" &&
          rpmbuild -ba \
            --define "_topdir $work/rpmbuild" \
            --define "_sourcedir $work/sources-$entry_library" \
            "$work/$spec.spec"
      } >> "$build_log" 2>&1
      rc=$?
      set -e
      [ "$rc" -eq 0 ] || { tail -n 80 "$build_log" >&2; return "$rc"; }
      built="$(find "$work/rpmbuild/RPMS" -type f -name "$spec*-$entry_version-*.rpm" \
        ! -name '*-debuginfo-*' ! -name '*-debugsource-*')"
      [ -n "$built" ] || die "rpmbuild did not produce $spec $entry_version"
      # shellcheck disable=SC2086 # one path per line, no spaces in names
      dnf -y install $built >> "$build_log" 2>&1 ||
        die "cannot install the $spec packages just built"
      continue
    fi

    if [ "$TARGET_BUILD_MODE" = zypper ]; then
      # openSUSE: zypper has no builddep for a spec file, so install what
      # rpmspec lists (one capability per line, "name >= version" too).
      buildreqs=()
      mapfile -t buildreqs < <(rpmspec -q --buildrequires \
        --define "dist $TARGET_DIST_TAG" "$work/$spec.spec")
      set +e
      {
        { [ "${#buildreqs[@]}" -eq 0 ] || zypper -n install "${buildreqs[@]}"; } &&
          rpmbuild -ba \
            --define "_topdir $work/rpmbuild" \
            --define "_sourcedir $work/sources-$entry_library" \
            --define "dist $TARGET_DIST_TAG" \
            "$work/$spec.spec"
      } >> "$build_log" 2>&1
      rc=$?
      set -e
      [ "$rc" -eq 0 ] || { tail -n 80 "$build_log" >&2; return "$rc"; }
      built="$(find "$work/rpmbuild/RPMS" -type f -name "$spec*-$entry_version-*.rpm" \
        ! -name '*-debuginfo-*' ! -name '*-debugsource-*')"
      [ -n "$built" ] || die "rpmbuild did not produce $spec $entry_version"
      # shellcheck disable=SC2086 # one path per line, no spaces in names
      zypper -n --no-gpg-checks install --allow-unsigned-rpm $built >> "$build_log" 2>&1 ||
        die "cannot install the $spec packages just built"
      continue
    fi

    set +e
    mock -r "$config" --buildsrpm \
      --spec "$work/$spec.spec" \
      --sources "$work/sources-$entry_library" \
      --resultdir "$srpm_dir" >> "$build_log" 2>&1
    rc=$?
    set -e
    [ "$rc" -eq 0 ] || { tail -n 50 "$build_log" >&2; return "$rc"; }
    srpms+=("$(find "$srpm_dir" -maxdepth 1 -name '*.src.rpm' -print -quit)")
  done

  if [ "$TARGET_BUILD_MODE" != mock ]; then
    find "$work/rpmbuild/SRPMS" -type f -name '*.src.rpm' \
      -exec cp {} "$artifact_dir/srpm/" \;
    find "$work/rpmbuild/RPMS" -type f -name '*.rpm' \
      -exec cp {} "$artifact_dir/rpms/" \;
  else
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
    # The source RPMs Mock built first, not the chain's own copies.
    cp "${srpms[@]}" "$artifact_dir/srpm/"
    find "$chain_dir/results" -type f -name '*.rpm' ! -name '*.src.rpm' \
      -exec cp {} "$artifact_dir/rpms/" \;
  fi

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
  install-names) [ "$#" -eq 2 ] || { usage; exit 2; }; cmd_install_names "$@" ;;
  plan) [ "$#" -eq 4 ] || { usage; exit 2; }; cmd_plan "$@" ;;
  collect) [ "$#" -ge 5 ] || { usage; exit 2; }; cmd_collect "$@" ;;
  fetch-source) [ "$#" -eq 3 ] || { usage; exit 2; }; cmd_fetch_source "$@" ;;
  build) [ "$#" -ge 7 ] || { usage; exit 2; }; cmd_build "$@" ;;
  *) usage; exit 2 ;;
esac
