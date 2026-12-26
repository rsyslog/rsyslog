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
# Helper for .github/workflows/sister_lib_apk.yml: packages the rsyslog
# project's own libraries as APKs for the Alpine package archive targets.
# Native layout: each library starts from Alpine's own aports APKBUILD of
# the target branch and only gets our release tarball and version, so the
# package names, split and configure choices stay Alpine's and our packages
# replace the distribution's in place.  See .github/SISTER_LIB_PACKAGES.md.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SISTER_LIB_HELPER="${SISTER_LIB_HELPER:-$SCRIPT_DIR/sister-lib-packages.sh}"

# Build order: a library only depends on libraries listed before it
# (follows .github/package-build-graph.yml).
APK_LIBRARIES="libestr libfastjson liblognorm librelp liblogging"

# Alpine's published signing key file name of this archive (same RSA key
# as the rsyslog Alpine daily stable repositories).
APK_KEY_NAME=rsyslog-alpine-archive.rsa.pub
# Builds never see the archive key: they sign with a key made for the run,
# and the publish job re-signs the finished packages (see resign).
BUILD_KEY=rsyslog-alpine-build.rsa

usage() {
  cat >&2 <<'EOF'
usage: sister-lib-apk.sh <command> [args]

  target-config <target>
      Print the target's settings as shell assignments.
  fetch-baseline <target> <out-dir>
      Sparse-clone the target's aports branch and copy main/<library> of
      every target library to <out-dir>/<library>.  Prints the aports commit.
  package-version <baseline-dir> <library> <upstream-version> [release]
      Print "<pkgver> <pkgrel>" of our package: the upstream version, with
      "_p1" appended when Alpine packages the same upstream version (so
      ours sorts above it), and pkgrel = release - 1 (release defaults to 1).
  published-versions <index-dir>
      Print "<arch> <name> <version>" of every package in the verified
      <index-dir>/<arch>/APKINDEX.tar.gz files.
  plan <target> <baseline-dir> <index-dir|-> <requested> <force>
      Print "library=version[-release]" for each library to build, in
      build order.  <requested> is empty (latest release of every target
      library) or a space-separated list of library[=version[-release]].
      Libraries whose package version is in the index of every target
      architecture are skipped unless <force> is true.
  prepare <baseline-dir> <sources-dir> <out-dir> <library=version[-release]>...
      Write <out-dir>/main/<library>/ with the adapted APKBUILD, the
      release tarball and the Alpine patches that still apply.
  build <prepared-dir> <out-dir> <arch> <dep-repo-url|-> <library=version[-release]>...
      Run as root inside an alpine:<version> container: build the libraries
      in order with abuild (each one against the ones built before it),
      signed with the run's own key /runner-temp/rsyslog-alpine-build.rsa
      (never the archive key), and put the APKs, APKBUILDs and the shared
      objects of ours and of Alpine's packages (for the ABI check) below
      <out-dir>.  With a <dep-repo-url>, /runner-temp/rsyslog-alpine-archive.rsa.pub
      must hold the verified archive public key.
  resign <in-dir> <out-dir> <private-key> <public-key> <build-public-key>
      Run inside an Alpine container with abuild: check that every APK in
      <in-dir> carries a valid signature of the build's run key
      <build-public-key>, replace it by one made with <private-key> (named
      after <public-key>) and write the packages to <out-dir>; package
      content and control data stay byte for byte the same.
  abi-check <abi-dir>
      Compare every shared object of our packages with the one of the same
      soname in Alpine's package (abidiff and the exported symbol list).
      Fails when a soname changes, a symbol is removed or abidiff reports
      an incompatible change.
  generate-index <apk-dir> <previous-index|-> <repo-dir> <arch> <private-key> <public-key>
      Copy the APKs to <repo-dir>/<arch> and write the signed index there,
      merged with the previous index.
  apk-versions <baseline-dir> <library=version[-release]>...
      Print "library=<pkgver>-r<pkgrel>" for each entry.
  fetch-index <repo-url> <out-dir> <public-key-sha256> <arch>...
      Run inside an Alpine container: download and verify the signed
      APKINDEX of each architecture to <out-dir>/<arch>/ (nothing for an
      empty prefix; a transport error is never taken for one).
  verify-published <repo-url> <arch> <public-key-sha256> <library=apk-version>...
      Run inside an alpine:<version> container: install the exact
      published packages (with -dev) and smoke-test them with Alpine's own
      rsyslog (imrelp, omrelp, mmnormalize) and lognormalizer.
  verify-local <apk-dir> <arch> <library=apk-version>...
      The same install test with the APK files of a build (signed with the
      run's key <apk-dir>/rsyslog-alpine-build.rsa.pub), before publication.
EOF
}

die() {
  printf 'error: %s\n' "$*" >&2
  exit 1
}

cmd_target_config() {
  local target="$1" version
  case "$target" in
    alpine-3.23 | alpine-3.24 | alpine-3.25) version="${target#alpine-}" ;;
    *) die "unknown Alpine target: $target" ;;
  esac
  cat <<EOF
TARGET_LIBRARIES="$APK_LIBRARIES"
TARGET_ALPINE_VERSION="$version"
TARGET_ALPINE_BRANCH="$version-stable"
TARGET_IMAGE="alpine:$version"
TARGET_PREFIX="apk/libs/alpine/$version"
TARGET_DISTRO_NAME="Alpine Linux $version"
TARGET_ARCHITECTURES="x86_64 aarch64"
EOF
}

load_target() {
  eval "$(cmd_target_config "$1")"
}

valid_library() {
  case " $APK_LIBRARIES " in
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

# Split "library=version[-release]" into the globals ENTRY_LIBRARY,
# ENTRY_VERSION and ENTRY_RELEASE (default 1).
parse_entry() {
  local entry="$1" rest
  ENTRY_LIBRARY="${entry%%=*}"
  [ "$ENTRY_LIBRARY" != "$entry" ] || die "entry needs a version: $entry"
  rest="${entry#*=}"
  ENTRY_VERSION="${rest%%-*}"
  ENTRY_RELEASE=1
  [ "$rest" = "$ENTRY_VERSION" ] || ENTRY_RELEASE="${rest#*-}"
  valid_library "$ENTRY_LIBRARY" || die "unknown library: $ENTRY_LIBRARY"
  valid_version "$ENTRY_VERSION" || die "invalid version in $entry"
  valid_release "$ENTRY_RELEASE" || die "invalid package release in $entry"
}

cmd_fetch_baseline() {
  local target="$1" out_dir="$2" work remote attempt fetched=false library sha
  load_target "$target"
  work="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$work'" RETURN
  for attempt in 1 2 3; do
    for remote in https://gitlab.alpinelinux.org/alpine/aports.git \
      https://github.com/alpinelinux/aports.git; do
      rm -rf "$work/aports"
      # shellcheck disable=SC2046 # one sparse path per library
      if timeout 180s git clone --quiet --depth 1 --branch "$TARGET_ALPINE_BRANCH" \
        --filter=blob:none --sparse "$remote" "$work/aports" &&
        timeout 120s git -C "$work/aports" sparse-checkout set \
          $(printf 'main/%s ' $TARGET_LIBRARIES); then
        fetched=true
        break 2
      fi
      echo "warning: aports fetch from $remote failed (attempt $attempt/3)" >&2
    done
    sleep "$((attempt * 10))"
  done
  [ "$fetched" = true ] || die "could not fetch aports $TARGET_ALPINE_BRANCH"
  mkdir -p "$out_dir"
  for library in $TARGET_LIBRARIES; do
    [ -f "$work/aports/main/$library/APKBUILD" ] ||
      die "aports $TARGET_ALPINE_BRANCH has no main/$library/APKBUILD"
    rm -rf "${out_dir:?}/$library"
    cp -a "$work/aports/main/$library" "$out_dir/$library"
  done
  sha="$(git -C "$work/aports" rev-parse HEAD)"
  printf '%s\n' "$sha" > "$out_dir/aports-commit"
  printf '%s\n' "$sha"
}

# Alpine's upstream version of a library (pkgver= of its APKBUILD).
alpine_version() {
  local apkbuild="$1/$2/APKBUILD" version
  [ -f "$apkbuild" ] || die "missing baseline $apkbuild"
  version="$(sed -n 's/^pkgver=//p' "$apkbuild" | head -n 1)"
  [ -n "$version" ] || die "$apkbuild has no pkgver"
  printf '%s\n' "$version"
}

cmd_package_version() {
  local baseline_dir="$1" library="$2" version="$3" release="${4:-1}" pkgver
  valid_library "$library" || die "unknown library: $library"
  valid_version "$version" || die "invalid version: $version"
  valid_release "$release" || die "invalid package release: $release"
  pkgver="$version"
  if [ "$(alpine_version "$baseline_dir" "$library")" = "$version" ]; then
    # Same upstream as Alpine: our revision goes after it, so that
    # 0.1.11_p1-r0 sorts above Alpine's 0.1.11-r4.
    pkgver="${version}_p1"
  fi
  printf '%s %s\n' "$pkgver" "$((release - 1))"
}

cmd_published_versions() {
  local index_dir="$1" index arch
  [ -d "$index_dir" ] || return 0
  for index in "$index_dir"/*/APKINDEX.tar.gz; do
    [ -f "$index" ] || continue
    arch="$(basename "$(dirname "$index")")"
    tar -xOzf "$index" APKINDEX | awk -v a="$arch" -v RS='' -F '\n' '
      { n = ""; v = ""
        for (i = 1; i <= NF; i++) {
          if ($i ~ /^P:/) n = substr($i, 3)
          if ($i ~ /^V:/) v = substr($i, 3)
        }
        if (n != "" && v != "") print a, n, v
      }'
  done
}

cmd_plan() {
  local target="$1" baseline_dir="$2" index_dir="$3" requested="$4" force="$5"
  local entry library version release published pkgver pkgrel arch missing
  local -A wanted=()
  load_target "$target"
  [ -n "$requested" ] || requested="$TARGET_LIBRARIES"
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
  published=""
  [ "$index_dir" = - ] || published="$(cmd_published_versions "$index_dir")"
  for library in $APK_LIBRARIES; do
    [ -n "${wanted[$library]+set}" ] || continue
    version="${wanted[$library]}"
    release=""
    case "$version" in
      *-*) release="${version#*-}"; version="${version%%-*}" ;;
    esac
    [ -n "$version" ] || version="$("$SISTER_LIB_HELPER" latest-version "$library")"
    valid_version "$version" || die "invalid version for $library: $version"
    [ -z "$release" ] || valid_release "$release" ||
      die "invalid package release for $library: $release"
    read -r pkgver pkgrel < <(cmd_package_version "$baseline_dir" "$library" "$version" "${release:-1}")
    if [ "$force" != true ]; then
      missing=false
      for arch in $TARGET_ARCHITECTURES; do
        grep -Fxq "$arch $library $pkgver-r$pkgrel" <<< "$published" || missing=true
      done
      if [ "$missing" = false ]; then
        echo "$library $pkgver-r$pkgrel is already published for $target; skipping" >&2
        continue
      fi
    fi
    printf '%s=%s%s\n' "$library" "$version" "${release:+-$release}"
  done
}

cmd_prepare() {
  local baseline_dir="$1" sources_dir="$2" out_dir="$3"
  shift 3
  local entry pkgver pkgrel tarball dest
  [ "$#" -gt 0 ] || die "nothing to prepare"
  rm -rf "$out_dir"
  mkdir -p "$out_dir/main"
  for entry in "$@"; do
    parse_entry "$entry"
    read -r pkgver pkgrel < <(cmd_package_version "$baseline_dir" \
      "$ENTRY_LIBRARY" "$ENTRY_VERSION" "$ENTRY_RELEASE")
    tarball="$ENTRY_LIBRARY-$ENTRY_VERSION.tar.gz"
    [ -f "$sources_dir/$tarball" ] || die "missing source $sources_dir/$tarball"
    dest="$out_dir/main/$ENTRY_LIBRARY"
    cp -a "$baseline_dir/$ENTRY_LIBRARY" "$dest"
    cp "$sources_dir/$tarball" "$dest/$tarball"
    python3 -I - "$dest" "$ENTRY_LIBRARY" "$ENTRY_VERSION" "$pkgver" "$pkgrel" \
      "$(alpine_version "$baseline_dir" "$ENTRY_LIBRARY")" <<'PY'
import pathlib
import re
import sys

dest = pathlib.Path(sys.argv[1])
library, upstream, pkgver, pkgrel, alpine_version = sys.argv[2:7]
path = dest / "APKBUILD"
text = path.read_text(encoding="utf-8")


def assignment(name):
    """Return the match of a top-level (possibly multi-line) assignment."""
    match = re.search(
        rf'(?ms)^{name}=(?:"(?P<dq>.*?)"|\'(?P<sq>.*?)\'|(?P<bare>[^\n]*))$', text)
    if not match:
        raise SystemExit(f"{library}: APKBUILD has no {name}= assignment")
    return match


def replace(name, value, quote=True):
    global text
    match = assignment(name)
    value = f'"{value}"' if quote else value
    text = text[: match.start()] + f"{name}={value}" + text[match.end():]


replace("pkgver", pkgver, quote=False)
replace("pkgrel", pkgrel, quote=False)

# The release tarball replaces Alpine's download.  Alpine's patches belong
# to Alpine's upstream version: they stay only when ours is the same
# version (then they still apply), otherwise our release already contains
# or supersedes them.
match = assignment("source")
entries = (match.group("dq") or match.group("sq") or match.group("bare") or "").split()
patches = [e for e in entries if e.endswith(".patch") and "::" not in e and "/" not in e]
tarball = f"{library}-{upstream}.tar.gz"
if upstream == alpine_version:
    kept = patches
else:
    kept = []
    for patch in patches:
        (dest / patch).unlink(missing_ok=True)
replace("source", "\n\t".join([tarball] + kept) + "\n\t")

# Our tarball unpacks to <library>-<upstream>, not <pkgname>-<pkgver>.
if pkgver != upstream:
    text = text.replace('\nsource="', f'\nbuilddir="$srcdir/{library}-{upstream}"\nsource="', 1)

# Release tarballs ship a generated configure; Alpine's GitHub snapshot
# downloads do not and run autogen.sh.
text = re.sub(r'(?m)^(\s*)\./autogen\.sh\s*$', r'\1[ -x ./configure ] || ./autogen.sh', text)

# update_config_sub/_guess fail when nothing needed an update, which is
# the case for our release tarballs (made with current autotools).
text = re.sub(r'(?m)^(\s*)(update_config_(?:sub|guess))\s*$', r'\1\2 || :', text)

# abuild checksum recreates the checksums from the prepared files.
text, count = re.subn(r'(?ms)^sha512sums=(".*?"|\'.*?\'|[^\n]*)\s*$', "", text)
if count != 1:
    raise SystemExit(f"{library}: APKBUILD has no unique sha512sums assignment")

header = (f"# Prepared for packages.rsyslog.com from Alpine's aports APKBUILD:\n"
          f"# rsyslog release tarball {tarball}, Alpine version {alpine_version}.\n")
path.write_text(header + text.rstrip() + "\n", encoding="utf-8")
PY
    echo "Prepared $ENTRY_LIBRARY $pkgver-r$pkgrel (Alpine has $(alpine_version "$baseline_dir" "$ENTRY_LIBRARY"))" >&2
  done
}

cmd_build() {
  local prepared_dir="$1" out_dir="$2" arch="$3" dep_repo_url="$4"
  shift 4
  local entry library names=() pkg file
  [ "$#" -gt 0 ] || die "nothing to build"
  [ "$(apk --print-arch)" = "$arch" ] ||
    die "builder architecture $(apk --print-arch) does not match $arch"
  [ -f "/runner-temp/$BUILD_KEY" ] || die "missing run signing key"
  for entry in "$@"; do
    parse_entry "$entry"
    names+=("$ENTRY_LIBRARY")
  done

  apk update >/dev/null
  apk add alpine-sdk bash python3 sudo >/dev/null

  # Alpine's own packages for the ABI comparison, fetched before our
  # repositories are configured.
  mkdir -p "$out_dir/distro-apks"
  apk fetch --no-cache -o "$out_dir/distro-apks" "${names[@]}"

  adduser -D builder
  addgroup builder abuild
  echo "builder ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/builder
  chmod 440 /etc/sudoers.d/builder
  install -d -m 775 -o builder -g abuild /var/cache/distfiles
  install -d -m 700 -o builder -g builder /home/builder/.abuild
  install -m 600 -o builder -g builder "/runner-temp/$BUILD_KEY" \
    "/home/builder/.abuild/$BUILD_KEY"
  install -m 644 -o builder -g builder "/runner-temp/$BUILD_KEY.pub" \
    "/home/builder/.abuild/$BUILD_KEY.pub"
  install -m 644 "/runner-temp/$BUILD_KEY.pub" "/etc/apk/keys/$BUILD_KEY.pub"
  if [ "$dep_repo_url" != - ]; then
    # Libraries of earlier runs, signed with the archive key; only its
    # public half, verified by the caller, is needed here.
    [ -f "/runner-temp/$APK_KEY_NAME" ] || die "missing archive public key"
    install -m 644 "/runner-temp/$APK_KEY_NAME" "/etc/apk/keys/$APK_KEY_NAME"
    echo "$dep_repo_url" >> /etc/apk/repositories
  fi
  mkdir -p "$out_dir/repo/main/$arch"
  chown -R builder:abuild "$prepared_dir" "$out_dir/repo"
  # Each library builds against the ones built before it in this run.
  echo "$out_dir/repo/main" >> /etc/apk/repositories

  for library in "${names[@]}"; do
    echo "::group::abuild $library"
    su builder -c "
      set -e
      cd '$prepared_dir/main/$library'
      abuild checksum
      APORTSDIR='$prepared_dir' REPODEST='$out_dir/repo' \
        PACKAGER_PRIVKEY=/home/builder/.abuild/$BUILD_KEY \
        abuild -r
    "
    apk update >/dev/null
    echo "::endgroup::"
  done

  mkdir -p "$out_dir/apks" "$out_dir/apkbuilds"
  cp "$out_dir/repo/main/$arch/"*.apk "$out_dir/apks/"
  for library in "${names[@]}"; do
    cp "$prepared_dir/main/$library/APKBUILD" "$out_dir/apkbuilds/$library.APKBUILD"
  done
  cp "/runner-temp/$BUILD_KEY.pub" "$out_dir/apks/$BUILD_KEY.pub"
  apk --keys-dir /etc/apk/keys verify "$out_dir/apks/"*.apk ||
    die "one or more APKs failed signature or integrity verification"

  # Shared objects for the ABI check: ours and Alpine's, per library.
  for library in "${names[@]}"; do
    for pkg in ours distro; do
      mkdir -p "$out_dir/abi/$library/$pkg"
      if [ "$pkg" = ours ]; then
        file="$(find "$out_dir/apks" -name "$library-[0-9]*.apk" | head -n 1)"
      else
        file="$(find "$out_dir/distro-apks" -name "$library-[0-9]*.apk" | head -n 1)"
      fi
      [ -n "$file" ] || die "no $pkg $library APK found"
      tar -xzf "$file" -C "$out_dir/abi/$library/$pkg" 2>/dev/null || true
      [ -n "$(find "$out_dir/abi/$library/$pkg" -name 'lib*.so.*' -type f)" ] ||
        die "$pkg $library APK ($file) has no shared object"
    done
  done
  rm -rf "$out_dir/repo" "$out_dir/distro-apks"
}

cmd_abi_check() {
  local abi_dir="$1" library_dir library so soname distro_so rc failed=0 removed
  command -v abidiff >/dev/null || die "abidiff (abigail-tools) is not installed"
  for library_dir in "$abi_dir"/*/; do
    library="$(basename "$library_dir")"
    while IFS= read -r so; do
      soname="$(readelf -d "$so" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')"
      [ -n "$soname" ] || continue
      distro_so="$(
        find "$library_dir/distro" -name 'lib*.so.*' -type f | while IFS= read -r f; do
          [ "$(readelf -d "$f" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')" != "$soname" ] ||
            printf '%s\n' "$f"
        done | head -n 1
      )"
      if [ -z "$distro_so" ]; then
        echo "::error::$library: Alpine's package has no shared object with soname $soname"
        failed=1
        continue
      fi
      echo "::group::$library $soname: abidiff Alpine -> ours"
      rc=0
      abidiff --no-show-locs "$distro_so" "$so" || rc=$?
      echo "::endgroup::"
      # Exit status bits: 1 error, 2 usage error, 4 ABI change,
      # 8 incompatible ABI change.
      if [ $((rc & 11)) -ne 0 ]; then
        echo "::error::$library $soname: abidiff reports an incompatible change or failed (status $rc)"
        failed=1
      elif [ $((rc & 4)) -ne 0 ]; then
        echo "$library $soname: compatible ABI change (additions only)"
      else
        echo "$library $soname: ABI unchanged"
      fi
      removed="$(comm -23 \
        <(nm -D --defined-only "$distro_so" | awk '$2 ~ /[TDBRVWi]/ { print $3 }' | sort -u) \
        <(nm -D --defined-only "$so" | awk '$2 ~ /[TDBRVWi]/ { print $3 }' | sort -u))"
      if [ -n "$removed" ]; then
        echo "::error::$library $soname: symbols missing compared to Alpine's package: $(tr '\n' ' ' <<< "$removed")"
        failed=1
      fi
    done < <(find "$library_dir/ours" -name 'lib*.so.*' -type f | sort)
    # Every soname of Alpine's package must still be provided.
    while IFS= read -r so; do
      soname="$(readelf -d "$so" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')"
      [ -n "$soname" ] || continue
      [ -n "$(find "$library_dir/ours" -name "$soname*")" ] || {
        echo "::error::$library: our package lacks soname $soname of Alpine's package"
        failed=1
      }
    done < <(find "$library_dir/distro" -name 'lib*.so.*' -type f | sort)
  done
  [ "$failed" -eq 0 ] || die "ABI check failed"
}

cmd_resign() {
  local in_dir="$1" out_dir="$2" private_key="$3" public_key="$4" build_key="$5"
  local apk work name keys_dir build_keys
  [ -f "$private_key" ] || die "missing private key"
  [ -f "$public_key" ] || die "missing public key"
  [ -f "$build_key" ] || die "missing build public key"
  [ "$(basename "$build_key")" = "$BUILD_KEY.pub" ] || die "unexpected build key name"
  mkdir -p "$out_dir"
  work="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$work'" RETURN
  # Only packages the build signed get the archive signature.
  build_keys="$(mktemp -d)"
  cp "$build_key" "$build_keys/"
  apk --keys-dir "$build_keys" verify "$in_dir"/*.apk ||
    die "packages in $in_dir do not verify with the build's key"
  rm -rf "$build_keys"
  for apk in "$in_dir"/*.apk; do
    [ -f "$apk" ] || continue
    name="$(basename "$apk")"
    rm -rf "${work:?}"/*
    # An APK is three concatenated gzip streams: signature, control, data.
    # Keep control and data, sign the control stream anew (as abuild does).
    python3 -I - "$apk" "$work" <<'PY'
import io
import pathlib
import sys
import tarfile
import zlib

data = pathlib.Path(sys.argv[1]).read_bytes()
work = pathlib.Path(sys.argv[2])
members = []
pos = 0
while pos < len(data):
    stream = zlib.decompressobj(31)
    stream.decompress(data[pos:])
    if not stream.eof:
        raise SystemExit(f"{sys.argv[1]}: truncated gzip stream")
    end = len(data) - len(stream.unused_data)
    members.append(data[pos:end])
    pos = end
if len(members) != 3:
    raise SystemExit(f"{sys.argv[1]}: expected 3 gzip streams, found {len(members)}")
names = tarfile.open(fileobj=io.BytesIO(zlib.decompress(members[0], 31) + b"\0" * 1024)).getnames()
if len(names) != 1 or not names[0].startswith(".SIGN.RSA"):
    raise SystemExit(f"{sys.argv[1]}: first stream is not a single signature: {names}")
sig_type = names[0].split(".")[2]
(work / "control.tar.gz").write_bytes(members[1])
(work / "data.tar.gz").write_bytes(members[2])
(work / "type").write_text(sig_type)
PY
    abuild-sign -q --type "$(cat "$work/type")" --private "$private_key" \
      --public "$(basename "$public_key")" "$work/control.tar.gz"
    cat "$work/control.tar.gz" "$work/data.tar.gz" > "$out_dir/$name"
  done
  keys_dir="$work/keys"
  mkdir -p "$keys_dir"
  cp "$public_key" "$keys_dir/"
  apk --keys-dir "$keys_dir" verify "$out_dir"/*.apk ||
    die "re-signed APKs do not verify with $(basename "$public_key")"
}

cmd_generate_index() {
  local apk_dir="$1" previous_index="$2" repo_dir="$3" arch="$4"
  local private_key="$5" public_key="$6" index_path keys_dir
  [ -f "$private_key" ] || die "missing Alpine repository private key"
  [ -f "$public_key" ] || die "missing Alpine repository public key"
  mkdir -p "$repo_dir/$arch"
  find "$apk_dir" -maxdepth 1 -name '*.apk' -exec cp -a {} "$repo_dir/$arch/" \;
  index_path="$repo_dir/$arch/APKINDEX.tar.gz"
  keys_dir="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$keys_dir'" RETURN
  cp "$public_key" "$keys_dir/$(basename "$public_key")"
  if [ "$previous_index" != - ] && [ -s "$previous_index" ]; then
    apk --keys-dir "$keys_dir" index --merge --index "$previous_index" \
      --no-warnings --description "rsyslog project libraries" \
      --output "$index_path" "$repo_dir/$arch"/*.apk
  else
    apk --keys-dir "$keys_dir" index --no-warnings \
      --description "rsyslog project libraries" \
      --output "$index_path" "$repo_dir/$arch"/*.apk
  fi
  abuild-sign --type RSA256 --private "$private_key" \
    --public "$(basename "$public_key")" "$index_path"
  cp "$public_key" "$repo_dir/$(basename "$public_key")"
}

cmd_apk_versions() {
  local baseline_dir="$1" entry pkgver pkgrel
  shift
  for entry in "$@"; do
    parse_entry "$entry"
    read -r pkgver pkgrel < <(cmd_package_version "$baseline_dir" \
      "$ENTRY_LIBRARY" "$ENTRY_VERSION" "$ENTRY_RELEASE")
    printf '%s=%s-r%s\n' "$ENTRY_LIBRARY" "$pkgver" "$pkgrel"
  done
}

cmd_fetch_index() {
  local url="$1" out_dir="$2" key_sha256="$3"
  shift 3
  local tmp status code arch
  [[ "$url" == https://* ]] || die "HTTPS is required"
  [[ "$key_sha256" =~ ^[0-9a-f]{64}$ ]] || die "invalid public key SHA-256"
  [ ! -e "$out_dir" ] || die "$out_dir already exists"
  tmp="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$tmp'" RETURN
  fetch() {
    # A transport failure is never taken for an empty prefix.
    curl --proto '=https' --max-time 60 --retry 2 -sS -H 'Cache-Control: no-cache' \
      -o "$2" -w '%{http_code}' "$url/$1"
  }
  status="$(fetch publication-status.json "$tmp/status")"
  case "$status" in
    200 | 404) ;;
    *) die "unexpected HTTP $status for $url/publication-status.json" ;;
  esac
  mkdir -p "$tmp/keys" "$tmp/out"
  if [ "$status" = 200 ]; then
    code="$(fetch "$APK_KEY_NAME" "$tmp/keys/$APK_KEY_NAME")"
    [ "$code" = 200 ] || die "HTTP $code for $url/$APK_KEY_NAME"
    printf '%s  %s\n' "$key_sha256" "$tmp/keys/$APK_KEY_NAME" | sha256sum -c - >/dev/null ||
      die "published public key digest mismatch"
  fi
  for arch in "$@"; do
    code="$(fetch "$arch/APKINDEX.tar.gz" "$tmp/index")"
    case "$status:$code" in
      404:404) rm -f "$tmp/index"; continue ;;
      200:200) ;;
      *) die "inconsistent archive state: status=$status, $arch index=$code" ;;
    esac
    apk --keys-dir "$tmp/keys" verify "$tmp/index" >/dev/null ||
      die "$arch index signature does not verify"
    mkdir -p "$tmp/out/$arch"
    mv "$tmp/index" "$tmp/out/$arch/APKINDEX.tar.gz"
  done
  mkdir -p "$(dirname "$out_dir")"
  cp -R "$tmp/out" "$out_dir"
}

installed_version() {
  apk query --from installed --fields version --format json "$1" |
    sed -n 's/.*"version": "\([^"]*\)".*/\1/p'
}

cmd_verify_published() {
  local repo_url="$1" arch="$2" key_sha256="$3"
  shift 3
  local entry attempt ok=false packages=() actual
  [ "$#" -gt 0 ] || die "nothing to verify"
  [ "$(apk --print-arch)" = "$arch" ] || die "architecture mismatch"
  curl -fsSL "$repo_url/$APK_KEY_NAME" -o "/tmp/$APK_KEY_NAME"
  [ "$(sha256sum "/tmp/$APK_KEY_NAME" | awk '{ print $1 }')" = "$key_sha256" ] ||
    die "published public key digest mismatch"
  cp "/tmp/$APK_KEY_NAME" /etc/apk/keys/
  echo "$repo_url" >> /etc/apk/repositories
  for entry in "$@"; do
    valid_library "${entry%%=*}" || die "unknown library in $entry"
    packages+=("$entry" "${entry%%=*}-dev=${entry#*=}")
  done
  for attempt in $(seq 1 20); do
    if apk update --no-cache && apk add --no-cache "${packages[@]}"; then
      ok=true
      break
    fi
    echo "Published repository not ready yet, retrying ($attempt/20)..."
    [ "$attempt" -eq 20 ] || sleep 30
  done
  [ "$ok" = true ] || die "could not install the published packages"
  smoke_test "$@"
}

# Install checks shared by the local and the published test: the exact
# library and -dev packages are installed (by the caller), then Alpine's
# own rsyslog must keep working with our libraries: they are the highest
# versions, so they stay installed, and the modules that link them load.
smoke_test() {
  local entry actual
  for entry in "$@"; do
    for actual in "${entry%%=*}" "${entry%%=*}-dev"; do
      [ "$(installed_version "$actual")" = "${entry#*=}" ] ||
        die "$actual: installed $(installed_version "$actual"), expected ${entry#*=}"
    done
    echo "${entry%%=*} ${entry#*=} installed"
  done
  apk add --no-cache rsyslog rsyslog-relp rsyslog-mmnormalize
  for entry in "$@"; do
    actual="$(installed_version "${entry%%=*}")"
    [ "$actual" = "${entry#*=}" ] ||
      die "installing rsyslog replaced ${entry%%=*} ${entry#*=} by $actual"
  done
  printf '%s\n' 'version=2' 'rule=:%host:word% said %msg:rest%' > /tmp/test.rb
  cat > /tmp/rsyslog-libs.conf <<'EOF'
module(load="imrelp")
module(load="omrelp")
module(load="mmnormalize")
input(type="imrelp" port="20514")
action(type="mmnormalize" rulebase="/tmp/test.rb")
action(type="omrelp" target="127.0.0.1" port="20515")
EOF
  rsyslogd -N1 -f /tmp/rsyslog-libs.conf
  if command -v lognormalizer >/dev/null; then
    actual="$(echo 'alpha said hello world' | lognormalizer -r /tmp/test.rb -e json)"
    echo "$actual"
    grep -q '"host": "alpha"' <<< "$actual" || die "lognormalizer smoke test failed"
  fi
  echo "Alpine's rsyslog $(installed_version rsyslog) works with our libraries"
}

cmd_verify_local() {
  local apk_dir="$1" arch="$2"
  shift 2
  local entry files=()
  [ "$#" -gt 0 ] || die "nothing to verify"
  [ "$(apk --print-arch)" = "$arch" ] || die "architecture mismatch"
  cp "$apk_dir/$BUILD_KEY.pub" /etc/apk/keys/
  for entry in "$@"; do
    valid_library "${entry%%=*}" || die "unknown library in $entry"
    files+=("$apk_dir/${entry%%=*}-${entry#*=}.apk" "$apk_dir/${entry%%=*}-dev-${entry#*=}.apk")
  done
  apk add --no-cache "${files[@]}"
  smoke_test "$@"
}

command="${1:-}"
[ "$#" -eq 0 ] || shift
case "$command" in
  target-config) cmd_target_config "$@" ;;
  fetch-baseline) cmd_fetch_baseline "$@" ;;
  package-version) cmd_package_version "$@" ;;
  published-versions) cmd_published_versions "$@" ;;
  plan) cmd_plan "$@" ;;
  prepare) cmd_prepare "$@" ;;
  build) cmd_build "$@" ;;
  abi-check) cmd_abi_check "$@" ;;
  resign) cmd_resign "$@" ;;
  generate-index) cmd_generate_index "$@" ;;
  apk-versions) cmd_apk_versions "$@" ;;
  fetch-index) cmd_fetch_index "$@" ;;
  verify-published) cmd_verify_published "$@" ;;
  verify-local) cmd_verify_local "$@" ;;
  *) usage; exit 2 ;;
esac
