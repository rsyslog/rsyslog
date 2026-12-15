#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

die() { echo "ERROR: $*" >&2; exit 1; }

if [ "$#" -ne 9 ]; then
  cat >&2 <<'EOF'
Usage: rhel-daily-stable.sh <8|9|10> <mock-config> <native-srpm> <srpm-sha256> \
  <stamped-dist-tarball> <source-commit> <build-date> <revision> <new-artifact-dir>

An artifact-only build in a disposable, entitled native RHEL x86_64 Mock
environment. The tarball must be stamped before make dist. The caller must
verify upstream source provenance and supply the reviewed Red Hat SRPM digest.
EOF
  exit 2
fi
major="$1"; config="$2"; baseline="$3"; digest="$4"; tarball="$5"
source_commit="$6"; build_date="$7"; revision="$8"; output="$9"
case "$major" in 8|9|10) ;; *) die "expected a native RHEL major: 8, 9 or 10";; esac
[[ "$digest" =~ ^[0-9a-f]{64}$ ]] || die "expected a pinned source RPM SHA-256"
[[ "$source_commit" =~ ^[0-9a-f]{40}$ ]] || die "expected a full source commit SHA"
[[ "$revision" =~ ^[1-9][0-9]{0,8}$ ]] || die "expected a numeric RPM revision"
[[ -s "$baseline" && -s "$tarball" ]] || die "baseline and tarball must exist"
[[ ! -e "$output" && ! -L "$output" ]] || die "output directory must be new"
[ "$(uname -m)" = x86_64 ] || die "native pilot currently supports x86_64 only"

release_dir="$(cd "$(dirname "$0")" && pwd)"
py="${PYTHON:-python3}"
version="$("$py" "$release_dir/daily-version.py" version "$build_date")"
printf '%s  %s\n' "$digest" "$baseline" | sha256sum --check --status ||
  die "native SRPM digest mismatch"
LC_ALL=C rpmkeys --checksig "$baseline" | grep -Eq 'signatures OK$' ||
  die "native SRPM signature did not verify; use the approved Red Hat trust store"
IFS='|' read -r name vendor suffix arch < <(
  rpm -qp --qf '%{NAME}|%{VENDOR}|%{RELEASE}|%{ARCH}\n' "$baseline"
)
[[ "$name" = rsyslog && "$vendor" = 'Red Hat, Inc.' && "$arch" = src &&
   "$suffix" =~ (^|[.])el$major([._]|$) ]] ||
  die "source RPM is not a Red Hat rsyslog baseline for the requested major"

tarball="$(realpath -- "$tarball")"
baseline="$(realpath -- "$baseline")"
work="$(mktemp -d)"
unique="rsyslog-native-rhel-$(basename "$work" | tr -cd '[[:alnum:]]')"
mock_args=(-r "$config" --uniqueext "$unique"
           --disable-plugin=root_cache --disable-plugin=yum_cache --disable-plugin=ccache)
mock_started=0
cleanup() {
  if [ "$mock_started" -eq 1 ]; then
    mock "${mock_args[@]}" --clean >/dev/null 2>&1 || true
  fi
  rm -rf -- "$work"
}
trap cleanup EXIT
mkdir -- "$output"
output="$(realpath -- "$output")"
mkdir -p "$output/srpm" "$output/rpms" "$work/native" "$work/upstream"

# Treat only the pinned signed vendor package as native policy input.
rpm2cpio "$baseline" | (cd "$work/native" && cpio -id --quiet --no-absolute-filenames)
[[ -f "$work/native/rsyslog.spec" && ! -L "$work/native/rsyslog.spec" ]] ||
  die "no regular rsyslog.spec in the native source RPM"
tar -xzf "$tarball" -C "$work/upstream"
[[ -d "$work/upstream/rsyslog-$version" &&
   "$(find "$work/upstream" -mindepth 1 -maxdepth 1 | wc -l)" -eq 1 ]] ||
  die "dist tarball must have one root named rsyslog-$version"
grep -Fq "AC_INIT([rsyslog],[$version]," "$work/upstream/rsyslog-$version/configure.ac" ||
  die "dist tarball's configure.ac does not carry the calendar version"
cp -- "$tarball" "$work/native/rsyslog-$version.tar.gz"
cp -- "$work/native/rsyslog.spec" "$output/native-original.spec"
"$py" "$release_dir/rhel-daily-spec.py" "$work/native/rsyslog.spec" "$version" "$revision"
cp -- "$work/native/rsyslog.spec" "$output/rsyslog.spec"

mock_started=1
mock "${mock_args[@]}" --init
# Use actual chroot identity, not just a profile name.
mock "${mock_args[@]}" --chroot -- env "EXPECTED_MAJOR=$major" bash -se <<'NATIVE' \
  >"$output/native-repository-ids.txt"
. /etc/os-release
test "$ID" = rhel
test "${VERSION_ID%%.*}" = "$EXPECTED_MAJOR"
test "$(uname -m)" = x86_64
pattern="^(rhel-$EXPECTED_MAJOR-for-x86_64-(baseos|appstream)-rpms|codeready-builder-for-rhel-$EXPECTED_MAJOR-x86_64-rpms)$"
export LC_ALL=C
repos="$(dnf -q repolist --enabled | awk 'NR > 1 {print $1}')"
grep -Eq "^rhel-$EXPECTED_MAJOR-for-x86_64-baseos-rpms$" <<<"$repos"
grep -Eq "^rhel-$EXPECTED_MAJOR-for-x86_64-appstream-rpms$" <<<"$repos"
if grep -Evq "$pattern" <<<"$repos"; then exit 1; fi
printf '%s\n' "$repos"
NATIVE

mock "${mock_args[@]}" --no-clean --buildsrpm --spec "$work/native/rsyslog.spec" \
  --sources "$work/native" --resultdir "$output/srpm"
mapfile -d '' -t srpms < <(find "$output/srpm" -maxdepth 1 -type f -name '*.src.rpm' -print0)
[ "${#srpms[@]}" -eq 1 ] || die "expected one rebuilt SRPM"
mock "${mock_args[@]}" --no-clean --rebuild "${srpms[0]}" --resultdir "$output/rpms"

expected="$version-$revision.el$major"
shopt -s nullglob
for rpm_file in "$output"/rpms/*.rpm; do
  IFS='|' read -r pkg evr pkg_arch < <(rpm -qp --qf '%{NAME}|%{VERSION}-%{RELEASE}|%{ARCH}\n' "$rpm_file")
  [[ "$pkg_arch" = src ]] && continue
  [[ "$evr" = "$expected" && "$pkg_arch" =~ ^(x86_64|noarch)$ ]] ||
    die "$pkg has unexpected EVR or architecture"
  rpm -qpl "$rpm_file" >"$work/rpm-files"
  if [[ "$pkg" = rsyslog-gssapi ]]; then
    grep -Eq '/rsyslog/lmnsd_gssapi[.]so$' "$work/rpm-files" ||
      die "native rsyslog-gssapi is missing its stream driver"
  elif ! [[ "$pkg" =~ (debuginfo|debugsource)$ ]] &&
       grep -Eq '/rsyslog/lmnsd_gssapi[.]so$' "$work/rpm-files"; then
    die "rsyslog-gssapi stream driver emitted in the wrong package: $pkg"
  fi
  printf '%s\t%s\t%s\n' "$pkg" "$evr" "$pkg_arch"
done | sort >"$output/package-versions.tsv"
grep -q $'^rsyslog\t' "$output/package-versions.tsv" ||
  die "no native rsyslog binary RPM"
{
  printf 'target=rhel-%s-x86_64\nsource_commit=%s\nbuild_date=%s\n' "$major" "$source_commit" "$build_date"
  printf 'native_srpm_sha256=%s\nnative_srpm_release=%s\n' "$digest" "$suffix"
  printf 'dist_tarball_sha256=%s\n' "$(sha256sum "$tarball" | cut -d ' ' -f 1)"
} >"$output/build-provenance.txt"
