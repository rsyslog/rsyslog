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
# Helper for .github/workflows/sister_lib_deb.yml: packages the rsyslog
# project's own libraries as .deb packages for the Debian and Ubuntu
# targets of the package archive.  See .github/SISTER_LIB_PACKAGES.md.
#
# Packaging per target follows the rsyslog layout rule: native targets
# (Debian 12, 13, Ubuntu 26.04) reuse the distribution's own source
# packaging with our release tarball, PPA-layout targets (Ubuntu 22.04,
# 24.04) reuse the old Adiscon PPA packaging from rsyslog-pkg-ubuntu.
# liblogging is in no distribution any more; its packaging is kept in
# packaging/deb/archive-libs/liblogging.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
OWN_PACKAGING_DIR="${SISTER_LIB_DEB_PACKAGING_DIR:-$REPO_ROOT/packaging/deb/archive-libs}"
GRAPH_FILE="${PACKAGE_BUILD_GRAPH:-$REPO_ROOT/.github/package-build-graph.yml}"
RPM_LIB_HELPER="$SCRIPT_DIR/sister-lib-packages.sh"

# Build order: a library only depends on libraries listed before it
# (checked against the build graph by tests/sister-lib-deb.sh).
DEB_LIBRARIES="libestr libfastjson librelp liblogging liblognorm"

usage() {
  cat >&2 <<'EOF'
usage: sister-lib-deb.sh <command> [args]

  target-config <target>
      Print the target's settings as shell assignments.
  targets
      Print the names of all deb library targets.
  dependents <library>
      Print the libraries that need <library> according to the build graph.
  published <repo-dir> <suite>
      Print "source upstream revision" for every library source package in
      the verified Sources index below <repo-dir> (revision is the N of
      "+rsyslogN", 0 for packages that are not ours).
  plan <target> <repo-dir> <requested> <force>
      Print "library=version-revision" for each library to build, in build
      order.  <requested> is empty (latest release of each library) or a
      space-separated list of library[=version[-revision]].  Libraries
      whose upstream version is already published are skipped unless
      <force> is true; a library that needs a rebuilt library is rebuilt
      too, with the next free revision.
  prerequisites <repo-dir> <suite> <libs-url> <out-dir> <archs> <build-list>
      Download the newest published library and -dev packages of every
      library that the build list needs (build graph, transitively) but
      does not build itself, to <out-dir>/<arch>/.  Files are checked
      against the verified Packages index below <repo-dir>.  Without this,
      a partial build (e.g. liblognorm alone) would build against the
      distribution's libraries.
  installable <library> <upstream> <revision>
      Print the version and binary packages of our published source
      package, from the configured APT sources.
  package-version <target> <library> <version> <revision> <distro-version>
      Print the Debian version that our package gets.  <distro-version> is
      the distribution's version of the source package or "-".
  build <target> <arch> <sources-dir> <artifact-dir> <build-log> <ppa-packaging-dir> <library=version-revision>...
      Build source and binary packages in the given order inside a
      container of the target (run as root).  Each library is installed
      after its build, so later libraries build against it.
      Packages in $SISTER_LIB_DEB_PREREQ_DIR (from "prerequisites") are
      installed first.
      <ppa-packaging-dir> is a checkout of rsyslog-pkg-ubuntu ("-" for
      native targets).
  manifest <artifact-dir> <target> <arch> <build-list>
      Write SHA256SUMS and manifest.json for the artifacts.

  Used by the rsyslog daily-stable builds (apt_daily_stable.yml):

  lib-state <libs-url> <suite> <key-fingerprint> <state-file> <arch>...
      Read the signed indexes of a library prefix and write, for each
      architecture, the newest version of every binary package:
      "<arch> <package> <version> <sha256> <pool path>" lines, sorted.
      Fails if the prefix has nothing published.
  add-apt-source <libs-url> <suite> <key-fingerprint>
      Add the library prefix as an APT source with its signing key (run as
      root in the build container) and update the package lists.
  check-own-build-deps
      Fail unless the installed development packages of our libraries come
      from our packages (libestr-dev and libfastjson-dev must be installed).
  import <libs-url> <state-file> <daily-repo-dir> <suite> <arch> <artifact-dir>
      Copy every package of <arch> (and "all") from <state-file> that the
      verified daily-stable index below <daily-repo-dir> does not list yet
      into <artifact-dir>, checked against its signed SHA-256.
EOF
}

die() {
  printf 'error: %s\n' "$*" >&2
  exit 1
}

log() {
  printf '%s\n' "$*" >&2
}

cmd_targets() {
  echo "debian-12 debian-13 ubuntu-22.04 ubuntu-24.04 ubuntu-26.04"
}

cmd_target_config() {
  local target="$1"
  local distro version suite image layout series tag name
  case "$target" in
    debian-12) distro=debian version=12 suite=bookworm layout=native tag=deb12 name="Debian 12" ;;
    debian-13) distro=debian version=13 suite=trixie layout=native tag=deb13 name="Debian 13" ;;
    ubuntu-22.04) distro=ubuntu version=22.04 suite=jammy layout=ppa tag=ubuntu22.04 name="Ubuntu 22.04" ;;
    ubuntu-24.04) distro=ubuntu version=24.04 suite=noble layout=ppa tag=ubuntu24.04 name="Ubuntu 24.04" ;;
    ubuntu-26.04) distro=ubuntu version=26.04 suite=resolute layout=native tag=ubuntu26.04 name="Ubuntu 26.04" ;;
    *) die "unknown target: $target" ;;
  esac
  image="$distro:$version"
  series=-
  [ "$layout" != ppa ] || series="$suite"
  cat <<EOF
TARGET_LIBRARIES="$DEB_LIBRARIES"
TARGET_DISTRO="$distro"
TARGET_DISTRO_VERSION="$version"
TARGET_DISTRO_NAME="$name"
TARGET_SUITE="$suite"
TARGET_IMAGE="$image"
TARGET_LAYOUT="$layout"
TARGET_PPA_SERIES="$series"
TARGET_VERSION_TAG="$tag"
TARGET_PREFIX="apt/libs/$distro/$version"
TARGET_ARCHITECTURES="amd64 arm64"
EOF
}

load_target() {
  eval "$(cmd_target_config "$1")"
}

valid_library() {
  case " $DEB_LIBRARIES " in
    *" $1 "*) return 0 ;;
    *) return 1 ;;
  esac
}

valid_version() {
  [[ "$1" =~ ^[0-9]+(\.[0-9]+)+$ ]]
}

# Libraries that list <library> in their "needs" in the build graph file.
cmd_dependents() {
  local library="$1"
  [ -f "$GRAPH_FILE" ] || die "missing build graph: $GRAPH_FILE"
  awk -v lib="$library" '
    /^packages:/ { in_packages = 1; next }
    in_packages && /^  [A-Za-z0-9_-]+:[ \t]*$/ {
      name = $1; sub(/:$/, "", name); next
    }
    in_packages && /^    needs:/ {
      line = $0
      sub(/^    needs:[ \t]*\[/, "", line); sub(/\].*$/, "", line)
      n = split(line, needs, /[ \t]*,[ \t]*/)
      for (i = 1; i <= n; i++) {
        gsub(/[ \t]/, "", needs[i])
        if (needs[i] == lib) print name
      }
    }' "$GRAPH_FILE"
}

# Libraries that <library> needs directly, according to the build graph.
graph_needs() {
  local library="$1"
  [ -f "$GRAPH_FILE" ] || die "missing build graph: $GRAPH_FILE"
  awk -v lib="$library" '
    /^packages:/ { in_packages = 1; next }
    in_packages && /^  [A-Za-z0-9_-]+:[ \t]*$/ {
      name = $1; sub(/:$/, "", name); next
    }
    in_packages && name == lib && /^    needs:/ {
      line = $0
      sub(/^    needs:[ \t]*\[/, "", line); sub(/\].*$/, "", line)
      n = split(line, needs, /[ \t]*,[ \t]*/)
      for (i = 1; i <= n; i++) {
        gsub(/[ \t]/, "", needs[i])
        if (needs[i] != "") print needs[i]
      }
    }' "$GRAPH_FILE"
}

# Our libraries that the build list needs (transitively) but does not build.
missing_prerequisites() {
  local -a todo=() seen=()
  local entry library need building=" "
  for entry in "$@"; do
    building+="${entry%%=*} "
    todo+=("${entry%%=*}")
  done
  while [ "${#todo[@]}" -gt 0 ]; do
    library="${todo[0]}"
    todo=("${todo[@]:1}")
    while read -r need; do
      [ -n "$need" ] || continue
      case " ${seen[*]} " in *" $need "*) continue ;; esac
      seen+=("$need")
      todo+=("$need")
    done < <(graph_needs "$library")
  done
  for library in $DEB_LIBRARIES; do
    case " ${seen[*]} " in *" $library "*) ;; *) continue ;; esac
    case "$building" in *" $library "*) continue ;; esac
    echo "$library"
  done
}

cmd_prerequisites() {
  local repo_dir="$1" suite="$2" libs_url="${3%/}" out_dir="$4" archs="$5" build_list="$6"
  local -a entries=()
  local missing arch library package version sha path name actual best best_line line found
  read -r -a entries <<<"$build_list"
  missing="$(missing_prerequisites "${entries[@]}")"
  mkdir -p "$out_dir"
  [ -n "$missing" ] || { log "no prerequisites outside the build list"; return 0; }
  for arch in $archs; do
    mkdir -p "$out_dir/$arch"
    # "package version sha256 path" of the library and -dev packages of
    # the missing libraries.
    read_index "$repo_dir/dists/$suite/main/binary-$arch/Packages" |
      awk -v want=" $(tr '\n' ' ' <<<"$missing")" '
        function flush() {
          if (p != "" && p !~ /-dbgsym$/ && index(want, " " (src == "" ? p : src) " ") &&
              sec ~ /(^|\/)(libs|libdevel)$/)
            print (src == "" ? p : src), p, v, sha, f
          p = v = sha = f = src = sec = ""
        }
        /^Package:/ { p = $2 }
        /^Source:/ { src = $2 }
        /^Version:/ { v = $2 }
        /^Section:/ { sec = $2 }
        /^SHA256:/ { sha = $2 }
        /^Filename:/ { f = $2 }
        /^$/ { flush() }
        END { flush() }' > "$out_dir/$arch.entries"
    for library in $missing; do
      found=0
      while read -r package; do
        best=""
        best_line=""
        while read -r line; do
          version="$(awk '{ print $3 }' <<<"$line")"
          if [ -z "$best" ] || dpkg --compare-versions "$version" gt "$best"; then
            best="$version"
            best_line="$line"
          fi
        done < <(awk -v l="$library" -v p="$package" '$1 == l && $2 == p' "$out_dir/$arch.entries")
        read -r _ package version sha path <<<"$best_line"
        name="$(basename "$path")"
        case "$name" in
          *_all.deb|*_"$arch".deb) ;;
          *) die "unexpected package file $path" ;;
        esac
        curl -fsSL --retry 3 -o "$out_dir/$arch/$name" "$libs_url/$path"
        actual="$(sha256sum "$out_dir/$arch/$name" | awk '{ print $1 }')"
        [ "$actual" = "$sha" ] || die "$name does not match its signed SHA-256"
        log "prerequisite $package $version ($arch)"
        found=1
      done < <(awk -v l="$library" '$1 == l { print $2 }' "$out_dir/$arch.entries" | sort -u)
      [ "$found" -eq 1 ] ||
        die "$library is needed but neither built nor published for $arch; build it too"
    done
    rm -f "$out_dir/$arch.entries"
  done
}

# Read a deb822 index (plain or .xz) to stdout.
read_index() {
  local base="$1"
  if [ -f "$base" ]; then
    cat "$base"
  elif [ -f "$base.xz" ]; then
    xz -dc "$base.xz"
  fi
}

cmd_published() {
  local repo_dir="$1" suite="$2"
  read_index "$repo_dir/dists/$suite/main/source/Sources" |
    awk '
      /^Package:/ { pkg = $2 }
      /^Version:/ { ver = $2 }
      /^$/ { if (pkg != "") print pkg, ver; pkg = ""; ver = "" }
      END { if (pkg != "") print pkg, ver }' |
    while read -r pkg ver; do
      local upstream="${ver#*:}" revision=0
      upstream="${upstream%-*}"
      if [[ "$ver" =~ \+rsyslog([0-9]+) ]]; then
        revision="${BASH_REMATCH[1]}"
      fi
      echo "$pkg $upstream $revision"
    done
}

# Highest published revision of <library> <upstream>, 0 if none.
published_revision() {
  local published="$1" library="$2" upstream="$3"
  awk -v l="$library" -v u="$upstream" '
    $1 == l && $2 == u && $3 > max { max = $3 }
    END { print max + 0 }' <<<"$published"
}

latest_published_upstream() {
  local published="$1" library="$2"
  awk -v l="$library" '$1 == l { print $2 }' <<<"$published" |
    sort -V | tail -n 1
}

cmd_plan() {
  local target="$1" repo_dir="$2" requested="$3" force="$4"
  local published entry library version revision lib dep
  local -A want=() rev=()
  load_target "$target"
  published="$(cmd_published "$repo_dir" "$TARGET_SUITE")"

  if [ -z "$requested" ]; then
    for library in $TARGET_LIBRARIES; do
      requested+=" $library"
    done
  fi
  for entry in $requested; do
    library="${entry%%=*}"
    valid_library "$library" || die "unknown library: $library"
    revision=""
    if [ "$entry" = "$library" ]; then
      version="$("$RPM_LIB_HELPER" latest-version "$library")"
    else
      version="${entry#*=}"
      if [[ "$version" == *-* ]]; then
        revision="${version##*-}"
        version="${version%-*}"
        [[ "$revision" =~ ^[1-9][0-9]*$ ]] || die "invalid revision in $entry"
      fi
    fi
    valid_version "$version" || die "invalid version for $library: $version"
    if [ "$force" != true ] && [ -z "$revision" ] &&
       [ "$(published_revision "$published" "$library" "$version")" -gt 0 ]; then
      log "$library $version is already published for $target"
      continue
    fi
    want[$library]="$version"
    rev[$library]="$revision"
  done

  # A rebuilt library rebuilds everything that needs it on this target,
  # so that nothing keeps linking against an older build of it.
  for lib in $DEB_LIBRARIES; do
    [ -n "${want[$lib]:-}" ] || continue
    for dep in $(cmd_dependents "$lib"); do
      valid_library "$dep" || continue
      [ -z "${want[$dep]:-}" ] || continue
      version="$(latest_published_upstream "$published" "$dep")"
      [ -n "$version" ] || version="$("$RPM_LIB_HELPER" latest-version "$dep")"
      want[$dep]="$version"
      rev[$dep]=""
      log "$dep $version is rebuilt because it needs $lib"
    done
  done

  for lib in $DEB_LIBRARIES; do
    [ -n "${want[$lib]:-}" ] || continue
    revision="${rev[$lib]}"
    if [ -z "$revision" ]; then
      revision=$(($(published_revision "$published" "$lib" "${want[$lib]}") + 1))
    fi
    echo "$lib=${want[$lib]}-$revision"
  done
}

# Print "<version> <binary package>..." for our published source package
# <library> <upstream>-<revision> as apt sees it (run where the library
# repository is configured).
cmd_installable() {
  local library="$1" upstream="$2" revision="$3"
  apt-cache showsrc "$library" | awk -v up="$upstream" -v rev="+rsyslog$revision~" '
    function flush(  v) {
      v = version; sub(/^[0-9]+:/, "", v)
      if (version != "" && binaries != "" && index(v, up "-") == 1 && index(v, rev) > 0)
        print version, binaries
      version = ""; binaries = ""
    }
    /^Version:/ { version = $2 }
    /^Binary:/ { sub(/^Binary:[ \t]*/, ""); binaries = $0 }
    /^$/ { flush() }
    END { flush() }' |
    head -n 1 | sed 's/,//g'
}

cmd_package_version() {
  local target="$1" library="$2" version="$3" revision="$4" distro_version="$5"
  local epoch="" distro_upstream base
  load_target "$target"
  valid_library "$library" || die "unknown library: $library"
  valid_version "$version" || die "invalid version: $version"
  [[ "$revision" =~ ^[1-9][0-9]*$ ]] || die "invalid revision: $revision"
  if [ "$distro_version" = - ] || [ -z "$distro_version" ]; then
    base="$version-0"
  else
    if [[ "$distro_version" == *:* ]]; then
      epoch="${distro_version%%:*}:"
    fi
    distro_upstream="${distro_version#*:}"
    [[ "$distro_upstream" == *-* ]] ||
      die "$library: native distribution version $distro_version is not supported"
    distro_upstream="${distro_upstream%-*}"
    if dpkg --compare-versions "$version" gt "$distro_upstream"; then
      base="$epoch$version-0"
    elif dpkg --compare-versions "$version" eq "$distro_upstream"; then
      # Same upstream: our revision goes after the distribution's, so that
      # we sort above it (for example 0.1.11-1+rsyslog1~deb12).
      base="$distro_version"
    else
      die "$library $version is older than the distribution's $distro_version on $target"
    fi
  fi
  echo "$base+rsyslog$revision~$TARGET_VERSION_TAG"
}

# --- build (inside the target container) ---------------------------------

enable_source_indexes() {
  local file
  for file in /etc/apt/sources.list.d/*.sources; do
    [ -f "$file" ] || continue
    sed -i 's/^Types: deb$/Types: deb deb-src/' "$file"
  done
  if [ -f /etc/apt/sources.list ] && grep -q '^deb ' /etc/apt/sources.list &&
     ! grep -q '^deb-src ' /etc/apt/sources.list; then
    sed -n 's/^deb /deb-src /p' /etc/apt/sources.list >> /etc/apt/sources.list
  fi
}

apt_retry() {
  local attempt
  for attempt in 1 2 3; do
    if apt-get "$@"; then
      return 0
    fi
    [ "$attempt" -lt 3 ] || return 1
    sleep "$((attempt * 15))"
  done
}

# Highest Debian version on stdin (one per line), "-" when there is none.
max_version() {
  local best="" candidate
  while read -r candidate; do
    [ -n "$candidate" ] || continue
    case "$candidate" in *+rsyslog*) continue ;; esac
    if [ -z "$best" ] || dpkg --compare-versions "$candidate" gt "$best"; then
      best="$candidate"
    fi
  done
  echo "${best:--}"
}

# The distribution's version of a source package, "-" when it has none.
distro_source_version() {
  apt-cache showsrc "$1" 2>/dev/null | awk '/^Version:/ { print $2 }' | max_version
}

# The distribution's version of a binary package, "-" when it has none.
distro_binary_version() {
  apt-cache madison "$1" 2>/dev/null |
    awk -F'|' '$3 ~ /Packages/ { gsub(/ /, "", $2); print $2 }' | max_version
}

# Copy the packaging (a debian/ directory) for <library> into <src-dir>.
install_packaging() {
  local library="$1" src_dir="$2" ppa_dir="$3" distro_version="$4" work="$5"
  local packaging=""
  if [ -d "$OWN_PACKAGING_DIR/$library/debian" ]; then
    packaging="$OWN_PACKAGING_DIR/$library/debian"
    log "$library: packaging from $packaging"
  elif [ "$TARGET_LAYOUT" = ppa ]; then
    packaging="$ppa_dir/$library/$TARGET_PPA_SERIES/v8-stable/debian"
    [ -d "$packaging" ] || die "$library: no PPA packaging in $packaging"
    log "$library: packaging from rsyslog-pkg-ubuntu $library/$TARGET_PPA_SERIES/v8-stable"
  else
    [ "$distro_version" != - ] ||
      die "$library: the distribution has no source package to take packaging from"
    mkdir -p "$work/distro-source"
    (
      cd "$work/distro-source"
      apt_retry source --download-only "$library=$distro_version"
      dpkg-source --no-check -x --skip-patches ./*.dsc extracted >/dev/null
    )
    packaging="$work/distro-source/extracted/debian"
    log "$library: packaging from the distribution's source package $library $distro_version"
  fi
  rm -rf "$src_dir/debian"
  cp -a "$packaging" "$src_dir/debian"
  # Editor backups in the PPA tree are not packaging.
  find "$src_dir/debian" -name '*~' -delete
}

# Add a quilt patch <name> to the packaging that applies the sed expression
# <expr> to <file>... of the upstream source.  The source tree itself stays
# unchanged; dpkg-source applies the patch.
add_source_patch() {
  local src_dir="$1" name="$2" expr="$3" file
  shift 3
  local work
  work="$(mktemp -d)"
  mkdir -p "$src_dir/debian/patches"
  : > "$src_dir/debian/patches/$name"
  for file in "$@"; do
    [ -f "$src_dir/$file" ] || continue
    mkdir -p "$work/a/$(dirname "$file")" "$work/b/$(dirname "$file")"
    cp "$src_dir/$file" "$work/a/$file"
    sed "$expr" "$src_dir/$file" > "$work/b/$file"
    (cd "$work" && diff -u "a/$file" "b/$file") >> "$src_dir/debian/patches/$name" || true
  done
  rm -rf "$work"
  [ -s "$src_dir/debian/patches/$name" ] || die "patch $name changes nothing"
  if [ -s "$src_dir/debian/patches/series" ]; then
    sed -i -e '$a\' "$src_dir/debian/patches/series"
  fi
  echo "$name" >> "$src_dir/debian/patches/series"
}

# Known, narrow adjustments of reused packaging to newer upstream releases.
# Each one only fires when the release really changed in that way.
adjust_packaging() {
  local library="$1" src_dir="$2" docs
  case "$library" in
    librelp)
      # librelp 2.0 ships doc/relp.md instead of doc/relp.html.
      for docs in "$src_dir"/debian/*.docs; do
        [ -f "$docs" ] || continue
        if grep -qx 'doc/relp.html' "$docs" && [ ! -e "$src_dir/doc/relp.html" ] &&
           [ -e "$src_dir/doc/relp.md" ]; then
          sed -i 's|^doc/relp.html$|doc/relp.md|' "$docs"
          log "$library: $(basename "$docs"): doc/relp.html is doc/relp.md since 2.0"
        fi
      done
      ;;
    liblognorm)
      # The liblognorm 2.1.1 tarball lacks doc/turbo.rst and
      # doc/pdag_implementation_model.rst, which doc/index.rst references;
      # its Sphinx call treats that warning as an error (-W).  Build the
      # documentation without -W then, rather than drop it (fixed upstream
      # by shipping both pages, rsyslog/liblognorm#441).
      if grep -q 'turbo' "$src_dir/doc/index.rst" 2>/dev/null &&
         [ ! -e "$src_dir/doc/turbo.rst" ] &&
         grep -q '^SPHINXOPTS *= *-n -W' "$src_dir/doc/Makefile.am"; then
        add_source_patch "$src_dir" archive-sphinx-without-W.patch \
          's/^\(SPHINXOPTS *= *-n\) -W/\1/' doc/Makefile.am doc/Makefile.in
        log "$library: release lacks doc pages that its index references; docs built without -W"
      fi
      ;;
  esac
}

# Keep each patch that applies to the new upstream release, drop the ones
# that upstream already contains, and fail on any other.
filter_patches() {
  local library="$1" src_dir="$2"
  local series="$src_dir/debian/patches/series" line patch opts level kept=""
  [ -f "$series" ] || return 0
  while IFS= read -r line || [ -n "$line" ]; do
    case "$line" in ''|'#'*) continue ;; esac
    patch="${line%% *}"
    opts="${line#"$patch"}"
    level=1
    if [[ "$opts" =~ -p([0-9]) ]]; then
      level="${BASH_REMATCH[1]}"
    fi
    if (cd "$src_dir" && patch -s -f --dry-run -p"$level" < "debian/patches/$patch") >/dev/null 2>&1; then
      kept+="$line"$'\n'
      (cd "$src_dir" && patch -s -f -p"$level" < "debian/patches/$patch") >/dev/null
      log "$library: keeping patch $patch"
    elif (cd "$src_dir" && patch -s -f -R --dry-run -p"$level" < "debian/patches/$patch") >/dev/null 2>&1; then
      log "$library: dropping patch $patch, the release already contains it"
      rm -f "$src_dir/debian/patches/$patch"
    elif [[ "$patch" == spelling*.patch ]]; then
      # Distribution spelling fixes (typos in messages, docs and tests)
      # are cosmetic; newer releases fix part of them and change the
      # context of the rest (Debian 12 liblognorm 2.0.6 vs 2.1.1).
      # Debian itself drops them when it packages a new release.
      log "$library: dropping cosmetic patch $patch, it no longer applies to the release"
      rm -f "$src_dir/debian/patches/$patch"
    else
      die "$library: patch $patch neither applies to nor is contained in the release"
    fi
  done < "$series"
  # Undo the trial application; dpkg-source applies the kept patches.
  while IFS= read -r line; do
    [ -n "$line" ] || continue
    patch="${line%% *}"
    opts="${line#"$patch"}"
    level=1
    if [[ "$opts" =~ -p([0-9]) ]]; then
      level="${BASH_REMATCH[1]}"
    fi
    (cd "$src_dir" && patch -s -f -R -p"$level" < "debian/patches/$patch") >/dev/null
  done < <(printf '%s' "$kept" | tac)
  if [ -n "$kept" ]; then
    printf '%s' "$kept" > "$series"
  else
    rm -rf "$src_dir/debian/patches"
  fi
}

# Runtime library packages of a build: the .debs that ship lib*.so.N files.
runtime_debs() {
  local dir="$1" deb contents
  for deb in "$dir"/*.deb; do
    case "$deb" in *-dbgsym_*|*-dev_*) continue ;; esac
    # Capture the listing first: grep -q would end the pipe early.
    contents="$(dpkg-deb -c "$deb")"
    if grep -Eq '/lib[^/]*\.so\.[0-9]' <<<"$contents"; then
      echo "$deb"
    fi
  done
}

# abidiff each shared library of our runtime packages against the
# distribution's package of the same name and version <distro-version>.
# Removed or incompatibly changed symbols fail the build; added symbols are
# fine.  The soname must be the same.
abi_check() {
  local library="$1" out_dir="$2" distro_version="$3" work="$4"
  local deb name ours theirs lib soname their_lib their_version rc
  if [ "$distro_version" = - ]; then
    log "$library: no distribution package to compare the ABI with"
    return 0
  fi
  while read -r deb; do
    name="$(dpkg-deb -f "$deb" Package)"
    ours="$work/abi/ours-$name"
    theirs="$work/abi/theirs-$name"
    mkdir -p "$ours" "$theirs"
    dpkg-deb -x "$deb" "$ours"
    their_version="$(distro_binary_version "$name")"
    if [ "$their_version" = - ]; then
      log "$library: the distribution has no package $name; no ABI comparison"
      continue
    fi
    (cd "$work/abi" && apt_retry download "$name=$their_version" >/dev/null)
    dpkg-deb -x "$work/abi/${name}"_*.deb "$theirs"
    while IFS= read -r lib; do
      soname="$(objdump -p "$lib" | awk '$1 == "SONAME" { print $2 }')"
      [ -n "$soname" ] || continue
      their_lib="$(find "$theirs" -name "$soname" | head -n 1)"
      [ -n "$their_lib" ] ||
        die "$library: soname $soname of $name is not in the distribution's $name"
      their_lib="$(readlink -f "$their_lib")"
      rc=0
      abidiff --no-show-locs "$their_lib" "$lib" > "$work/abi/$soname.txt" 2>&1 || rc=$?
      cat "$work/abi/$soname.txt" >&2
      if [ $((rc & 1)) -ne 0 ] || [ $((rc & 2)) -ne 0 ]; then
        die "$library: abidiff could not compare $soname"
      fi
      if [ $((rc & 8)) -ne 0 ]; then
        die "$library: $soname is not ABI compatible with the distribution's $name"
      fi
      log "$library: $soname is ABI compatible with the distribution's $name (abidiff exit $rc)"
    done < <(find "$ours" -type f -name 'lib*.so.*')
    rm -rf "$ours" "$theirs" "$work/abi/${name}"_*.deb
  done < <(runtime_debs "$out_dir")
}

# Every library of ours that <deb> links against must come from a package
# of ours (version with +rsyslog), never from the distribution.
check_linked_libraries() {
  local library="$1" deb_dir="$2" work="$3"
  local deb extract file path owner version bad=0
  for deb in $(runtime_debs "$deb_dir"); do
    extract="$work/linkcheck"
    rm -rf "$extract"
    mkdir -p "$extract"
    dpkg-deb -x "$deb" "$extract"
    while IFS= read -r file; do
      while read -r path; do
        case "$path" in
          */libestr.so.*|*/libfastjson.so.*|*/liblognorm.so.*|*/librelp.so.*|*/liblogging-stdlog.so.*) ;;
          *) continue ;;
        esac
        owner="$(dpkg -S "$(readlink -f "$path")" 2>/dev/null | head -n 1 | cut -d: -f1)" || owner=""
        [ -n "$owner" ] || owner="$(dpkg -S "$path" 2>/dev/null | head -n 1 | cut -d: -f1)" || owner=""
        version="$(dpkg-query -W -f='${Version}' "$owner" 2>/dev/null || true)"
        if [[ "$version" != *+rsyslog* ]]; then
          log "$library: $(basename "$file") links $path from ${owner:-unknown} $version, not from our packages"
          bad=1
        fi
      done < <(ldd "$file" 2>/dev/null | awk '$2 == "=>" && $3 ~ /^\// { print $3 }')
    done < <(find "$extract" -type f -name 'lib*.so.*')
  done
  [ "$bad" -eq 0 ] || die "$library links against libraries that are not ours"
}

build_one() {
  local entry="$1" sources_dir="$2" artifact_dir="$3" ppa_dir="$4" log_file="$5"
  local library="${entry%%=*}" rest="${entry#*=}"
  local version="${rest%-*}" revision="${rest##*-}"
  local work src_dir tarball distro_version package_version rc deb
  work="$(mktemp -d)"
  tarball="$sources_dir/$library-$version.tar.gz"
  [ -f "$tarball" ] || die "missing source tarball $tarball"

  distro_version="$(distro_source_version "$library")"
  package_version="$(cmd_package_version "$TARGET_NAME" "$library" "$version" "$revision" "$distro_version")"
  log "=== $library $version: distribution has $distro_version, building $package_version"

  mkdir -p "$work/build"
  tar -xzf "$tarball" -C "$work/build"
  src_dir="$work/build/$library-$version"
  [ -d "$src_dir" ] || die "$tarball does not unpack to $library-$version"
  cp "$tarball" "$work/build/${library}_$version.orig.tar.gz"

  install_packaging "$library" "$src_dir" "$ppa_dir" "$distro_version" "$work"
  filter_patches "$library" "$src_dir"
  adjust_packaging "$library" "$src_dir"

  (
    cd "$src_dir"
    DEBFULLNAME="rsyslog project" DEBEMAIL="rsyslog@lists.adiscon.com" \
      dch --newversion "$package_version" --distribution "$TARGET_SUITE" \
      --force-distribution --force-bad-version \
      "Package archive build of upstream release v$version."
  ) >/dev/null

  apt_retry -y --no-install-recommends build-dep "$src_dir"

  local build_options="${DEB_BUILD_OPTIONS:-}"
  case " ${SISTER_LIB_DEB_NOCHECK:-} " in
    *" $library "*)
      log "$library: test suite disabled by SISTER_LIB_DEB_NOCHECK"
      build_options="${build_options:+$build_options }nocheck"
      ;;
  esac
  local -a build_env=(DEB_BUILD_OPTIONS="$build_options")
  if [ "$library" = librelp ]; then
    # librelp's tests replace internal functions with -Wl,--wrap against
    # its static archive; with LTO (Ubuntu's default -flto=auto) the
    # calls stay inside the LTO unit and the wrappers never run, so
    # client-source-reconnect fails.  Build librelp without LTO.
    build_env+=(DEB_CFLAGS_MAINT_APPEND=-fno-lto DEB_LDFLAGS_MAINT_APPEND=-fno-lto)
  fi
  set +e
  (
    cd "$src_dir"
    env "${build_env[@]}" dpkg-buildpackage -us -uc -j"$(nproc)"
  ) > "$work/build.log" 2>&1
  rc=$?
  set -e
  {
    echo "===== $library $package_version"
    cat "$work/build.log"
  } >> "$log_file"
  if [ "$rc" -ne 0 ]; then
    tail -n 200 "$work/build.log" >&2
    die "$library: dpkg-buildpackage failed (exit $rc)"
  fi

  local noepoch="${package_version#*:}"
  mkdir -p "$work/out"
  find "$work/build" -maxdepth 1 -type f \
    \( -name "*_${noepoch}_*.deb" -o -name "*_${noepoch}.dsc" \
       -o -name "*_${noepoch}_*.changes" -o -name "*_${noepoch}_*.buildinfo" \
       -o -name "${library}_${version}.orig.tar.*" \
       -o -name "${library}_${noepoch}.debian.tar.*" \
       -o -name "${library}_${noepoch}.diff.gz" \) \
    -exec cp -a {} "$work/out/" \;
  find "$work/out" -maxdepth 1 -name '*.deb' | grep -q . ||
    die "$library: no .deb packages were produced"

  abi_check "$library" "$work/out" "$distro_version" "$work"

  # Install the new runtime and development packages, so that the
  # libraries built after this one use them instead of the distribution's.
  local -a install=()
  for deb in "$work/out"/*.deb; do
    case "$deb" in *-dbgsym_*) continue ;; esac
    case "$(dpkg-deb -f "$deb" Section)" in
      libs|libdevel|*/libs|*/libdevel) install+=("$deb") ;;
    esac
  done
  [ "${#install[@]}" -gt 0 ] || die "$library: no library packages to install"
  apt_retry -y --no-install-recommends --allow-downgrades install "${install[@]}"
  check_linked_libraries "$library" "$work/out" "$work"

  cp -a "$work/out"/. "$artifact_dir/"
  rm -rf "$work"
}

cmd_build() {
  local target="$1" arch="$2" sources_dir="$3" artifact_dir="$4" log_file="$5" ppa_dir="$6"
  shift 6
  local entry
  load_target "$target"
  TARGET_NAME="$target"
  [ "$(dpkg --print-architecture)" = "$arch" ] ||
    die "this container builds $(dpkg --print-architecture), not $arch"
  [ "$#" -gt 0 ] || die "nothing to build"
  if [ "$TARGET_LAYOUT" = ppa ] && [ ! -d "$ppa_dir" ]; then
    die "$target needs a rsyslog-pkg-ubuntu checkout, got $ppa_dir"
  fi
  export DEBIAN_FRONTEND=noninteractive
  enable_source_indexes
  apt_retry update
  apt_retry -y --no-install-recommends install \
    abigail-tools binutils build-essential ca-certificates devscripts \
    dpkg-dev equivs fakeroot patch xz-utils
  mkdir -p "$artifact_dir"
  : > "$log_file"
  if [ -n "${SISTER_LIB_DEB_PREREQ_DIR:-}" ] &&
     compgen -G "$SISTER_LIB_DEB_PREREQ_DIR/*.deb" >/dev/null; then
    # Our published libraries that this run needs but does not build.
    apt_retry -y --no-install-recommends --allow-downgrades install \
      "$SISTER_LIB_DEB_PREREQ_DIR"/*.deb
  fi
  for entry in "$@"; do
    build_one "$entry" "$sources_dir" "$artifact_dir" "$ppa_dir" "$log_file"
  done
  cp "$log_file" "$artifact_dir/build.log"
}

cmd_manifest() {
  local artifact_dir="$1" target="$2" arch="$3" build_list="$4"
  (
    cd "$artifact_dir"
    find . -maxdepth 1 -type f \
      \( -name '*.deb' -o -name '*.dsc' -o -name '*.changes' -o -name '*.buildinfo' \
         -o -name '*.orig.tar.*' -o -name '*.debian.tar.*' -o -name '*.diff.gz' \) \
      -printf '%P\0' | sort -z | xargs -0 -r sha256sum > SHA256SUMS
  )
  python3 -I - "$artifact_dir" "$target" "$arch" "$build_list" <<'PY'
import json
import os
import sys

artifact_dir, target, arch, build_list = sys.argv[1:5]
files = []
with open(os.path.join(artifact_dir, "SHA256SUMS"), encoding="utf-8") as fh:
    for line in fh:
        digest, name = line.split(None, 1)
        name = name.strip()
        files.append({"name": name, "sha256": digest,
                      "size": os.path.getsize(os.path.join(artifact_dir, name))})
manifest = {
    "schema": 1,
    "package": "rsyslog-libraries",
    "channel": "libs",
    "target": target,
    "architecture": arch,
    "libraries": build_list.split(),
    "git_sha": os.environ.get("GITHUB_SHA", ""),
    "github_run_id": os.environ.get("GITHUB_RUN_ID", ""),
    "github_run_attempt": os.environ.get("GITHUB_RUN_ATTEMPT", ""),
    "files": files,
}
with open(os.path.join(artifact_dir, "manifest.json"), "w", encoding="utf-8") as fh:
    json.dump(manifest, fh, indent=2, sort_keys=True)
    fh.write("\n")
PY
}

# --- rsyslog daily-stable integration ----------------------------------

# Make sure the archive key <fpr> is in the local GPG keyring, which
# fetch-verified-indexes checks the signed index against.  A fresh build
# container has an empty keyring: fetch the published key, accept it only
# if it is exactly <fpr>, and import it.
import_archive_key() {
  local libs_url="${1%/}" fpr="$2" key_file actual
  if gpg --batch --list-keys "$fpr" >/dev/null 2>&1; then
    return 0
  fi
  key_file="$(mktemp)"
  curl -fsSL --retry 3 "$libs_url/rsyslog-archive-keyring.asc" -o "$key_file"
  actual="$(gpg --batch --with-colons --show-keys "$key_file" |
    awk -F: '$1 == "pub" { want = 1 } $1 == "fpr" && want { print $10; want = 0 }')"
  if [ "$(printf '%s' "$actual" | tr '[:lower:]' '[:upper:]')" != \
     "$(printf '%s' "$fpr" | tr '[:lower:]' '[:upper:]')" ]; then
    rm -f "$key_file"
    die "library repository key is $actual, expected $fpr"
  fi
  gpg --batch --import "$key_file" 2>/dev/null
  rm -f "$key_file"
  gpg --batch --list-keys "$fpr" >/dev/null 2>&1 || die "could not import archive key $fpr"
}

cmd_lib_state() {
  local libs_url="${1%/}" suite="$2" fpr="$3" state_file="$4"
  shift 4
  local work arch package line version best best_line
  import_archive_key "$libs_url" "$fpr"
  work="$(mktemp -d)"
  # shellcheck disable=SC2064 # expand the temporary path now
  trap "rm -rf -- '$work'" RETURN
  "$SCRIPT_DIR/debian-daily-stable.sh" fetch-verified-indexes \
    "$libs_url" "$work/repo" "$suite" main "$fpr" "$@"
  : > "$state_file.new"
  for arch in "$@"; do
    [ -f "$work/repo/dists/$suite/main/binary-$arch/Packages.xz" ] ||
      die "$libs_url has no published libraries for $arch"
    xz -dc "$work/repo/dists/$suite/main/binary-$arch/Packages.xz" |
      awk -v arch="$arch" '
        function flush() {
          if (p != "") print arch, p, v, sha, f
          p = v = sha = f = ""
        }
        /^Package:/ { p = $2 }
        /^Version:/ { v = $2 }
        /^SHA256:/ { sha = $2 }
        /^Filename:/ { f = $2 }
        /^$/ { flush() }
        END { flush() }' > "$work/entries"
    [ -s "$work/entries" ] || die "$libs_url has no published libraries for $arch"
    # Newest version per package, chosen with dpkg's ordering.
    while read -r package; do
      best=""
      best_line=""
      while read -r line; do
        version="$(awk '{ print $3 }' <<<"$line")"
        if [ -z "$best" ] || dpkg --compare-versions "$version" gt "$best"; then
          best="$version"
          best_line="$line"
        fi
      done < <(awk -v p="$package" '$2 == p' "$work/entries")
      echo "$best_line" >> "$state_file.new"
    done < <(awk '{ print $2 }' "$work/entries" | sort -u)
  done
  sort "$state_file.new" > "$state_file"
  rm -f "$state_file.new"
}

cmd_add_apt_source() {
  local libs_url="${1%/}" suite="$2" fpr="$3" actual keyring
  keyring=/etc/apt/keyrings/rsyslog-libs-keyring.asc
  install -d -m 755 /etc/apt/keyrings
  curl -fsSL --retry 3 "$libs_url/rsyslog-archive-keyring.asc" -o "$keyring"
  actual="$(gpg --batch --with-colons --show-keys "$keyring" |
    awk -F: '$1 == "pub" { want = 1 } $1 == "fpr" && want { print $10; want = 0 }')"
  [ "$(printf '%s' "$actual" | tr '[:lower:]' '[:upper:]')" = \
    "$(printf '%s' "$fpr" | tr '[:lower:]' '[:upper:]')" ] ||
    die "library repository key is $actual, expected $fpr"
  printf '%s\n' "Types: deb" "URIs: $libs_url" "Suites: $suite" \
    "Components: main" "Signed-By: $keyring" \
    > /etc/apt/sources.list.d/rsyslog-libs.sources
  apt_retry update
}

cmd_check_own_build_deps() {
  local package version bad=0
  for package in libestr-dev libfastjson-dev liblognorm-dev librelp-dev liblogging-stdlog-dev; do
    version="$(dpkg-query -W -f='${Version}' "$package" 2>/dev/null || true)"
    if [ -z "$version" ]; then
      case "$package" in
        libestr-dev|libfastjson-dev)
          log "$package is not installed"
          bad=1
          ;;
      esac
      continue
    fi
    case "$version" in
      *+rsyslog*) log "$package $version (ours)" ;;
      *)
        log "$package $version is the distribution's, not ours"
        bad=1
        ;;
    esac
  done
  [ "$bad" -eq 0 ] || die "rsyslog would not build against our own libraries"
}

cmd_import() {
  local libs_url="${1%/}" state_file="$2" repo_dir="$3" suite="$4" arch="$5" out_dir="$6"
  local listed entry_arch package version sha path name actual count=0
  listed="$(read_index "$repo_dir/dists/$suite/main/binary-$arch/Packages" |
    awk '/^Package:/ { p = $2 } /^Version:/ { v = $2 } /^Architecture:/ { a = $2 }
      /^$/ { if (p != "") print p, v, a; p = "" }
      END { if (p != "") print p, v, a }')"
  mkdir -p "$out_dir"
  while read -r entry_arch package version sha path; do
    [ "$entry_arch" = "$arch" ] || continue
    name="$(basename "$path")"
    case "$name" in
      *_all.deb|*_"$arch".deb) ;;
      *) die "unexpected package file $path" ;;
    esac
    if grep -Eqx "$(printf '%s' "$package $version" | sed 's/[.+~^$*[]/\\&/g') ($arch|all)" <<<"$listed"; then
      continue
    fi
    curl -fsSL --retry 3 -o "$out_dir/$name" "$libs_url/$path"
    actual="$(sha256sum "$out_dir/$name" | awk '{ print $1 }')"
    [ "$actual" = "$sha" ] || die "$name does not match its signed SHA-256"
    log "importing $package $version ($arch) from $libs_url"
    count=$((count + 1))
  done < "$state_file"
  log "$count library packages imported for $arch"
}

[ "$#" -ge 1 ] || { usage; exit 2; }
command="$1"
shift
case "$command" in
  targets) [ "$#" -eq 0 ] || { usage; exit 2; }; cmd_targets ;;
  target-config) [ "$#" -eq 1 ] || { usage; exit 2; }; cmd_target_config "$@" ;;
  dependents) [ "$#" -eq 1 ] || { usage; exit 2; }; cmd_dependents "$@" ;;
  published) [ "$#" -eq 2 ] || { usage; exit 2; }; cmd_published "$@" ;;
  plan) [ "$#" -eq 4 ] || { usage; exit 2; }; cmd_plan "$@" ;;
  prerequisites) [ "$#" -eq 6 ] || { usage; exit 2; }; cmd_prerequisites "$@" ;;
  installable) [ "$#" -eq 3 ] || { usage; exit 2; }; cmd_installable "$@" ;;
  package-version) [ "$#" -eq 5 ] || { usage; exit 2; }; cmd_package_version "$@" ;;
  build) [ "$#" -ge 7 ] || { usage; exit 2; }; cmd_build "$@" ;;
  manifest) [ "$#" -eq 4 ] || { usage; exit 2; }; cmd_manifest "$@" ;;
  lib-state) [ "$#" -ge 5 ] || { usage; exit 2; }; cmd_lib_state "$@" ;;
  add-apt-source) [ "$#" -eq 3 ] || { usage; exit 2; }; cmd_add_apt_source "$@" ;;
  check-own-build-deps) [ "$#" -eq 0 ] || { usage; exit 2; }; cmd_check_own_build_deps ;;
  import) [ "$#" -eq 6 ] || { usage; exit 2; }; cmd_import "$@" ;;
  *) usage; exit 2 ;;
esac
