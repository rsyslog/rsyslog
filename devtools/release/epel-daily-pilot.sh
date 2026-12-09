#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Build and test independent EPEL candidates. No signing or archive access.
set -euo pipefail

job="$(realpath -e "$1")"
source="$(realpath -e "$2")"
case "$EL_MAJOR:$ALMA_MINOR" in
    8:8.10|9:9.9|10:10.3) ;;
    *) echo "Unexpected EPEL target or native baseline" >&2; exit 1 ;;
esac
[[ "$BASELINE_SRPM" =~ ^rsyslog-[0-9][A-Za-z0-9._+-]*\.src\.rpm$ ]]
[[ "$BASELINE_SHA256" =~ ^[0-9a-f]{64}$ ]]
[[ "$VERSION" =~ ^8\.[0-9]{4}\.[1-9][0-9]?$ ]]
[[ "$RELEASE" =~ ^[1-9][0-9]*$ ]]

config="alma+epel-$EL_MAJOR-x86_64"
arch=x86_64
expected="$VERSION-$RELEASE.el$EL_MAJOR"
helper="$source/devtools/release/rpm-daily-stable.sh"
smoke="$source/devtools/release/package-feature-smoke.sh"
result="$job/result"
baseline="$job/baseline"
mkdir -p "$baseline" "$result"

# Mirror of the published AlmaLinux AppStream source archive. The full SRPM
# digest pins the spec, downstream patches, and bundled secondary sources.
mirror="https://ftp2.gwdg.de/pub/linux/almalinux-vault/$ALMA_MINOR/AppStream/Source/Packages/$BASELINE_SRPM"
curl --fail --location --retry 4 --connect-timeout 20 --max-time 120 \
    --proto '=https' --proto-redir '=https' \
    --output "$job/$BASELINE_SRPM" "$mirror"
printf '%s  %s\n' "$BASELINE_SHA256" "$job/$BASELINE_SRPM" | sha256sum --check
(
    cd "$baseline"
    rpm2cpio "$job/$BASELINE_SRPM" | cpio --extract --no-absolute-filenames --quiet
)
test -f "$baseline/rsyslog.spec"
test -f "$job/source.tar.gz"
test -f "$job/upstream-index"

# Keep non-primary sources local to the already pinned source RPM. EL8's
# old split documentation source must not follow the stamp in Version.
python3 - "$baseline" "$EL_MAJOR" "$source" "$job/policy.json" <<'PY'
import json
import re
import sys
from pathlib import Path

directory, major, source, output = sys.argv[1:]
directory = Path(directory)
spec = directory / "rsyslog.spec"
text = spec.read_text(encoding="utf-8")
if major == "8":
    # Drop only the prep block for the obsolete split HTML doc archive.
    # The pinned daily dist tarball already contains current doc sources.
    text, replaced = re.subn(
        r"(?ms)^# set up rsyslog-doc sources\n.*?"
        r"^# set up rsyslog sources\n%setup -q -D\n",
        "%setup -q\n", text,
    )
    if replaced != 1:
        raise SystemExit("EL8 documentation prep changed; review native spec")
    text, removed = re.subn(r"(?m)^Source1:.*\n", "", text)
    if removed != 1:
        raise SystemExit("EL8 documentation source changed; review native spec")
else:
    # Preserve the bundled qpid-proton version, never download an upstream
    # replacement for secondary sources during candidate preparation.
    text, localized = re.subn(
        r"(?m)^(Source5:\s*)https://archive\.apache\.org/dist/qpid/proton/"
        r"%\{qpid_proton_v\}/(qpid-proton-%\{qpid_proton_v\}\.tar\.gz)$",
        r"\g<1>\2", text,
    )
    if localized != 1:
        raise SystemExit("qpid-proton source declaration changed; review native spec")
    for line in text.splitlines():
        if re.match(r"^Source[1-9][0-9]*:\s*https?://", line):
            raise SystemExit(f"unreviewed remote secondary source: {line}")

spec.write_text(text, encoding="utf-8")
# Reuse exact already reviewed downstream patch hashes, GSSAPI ownership,
# and the common RPM feature overlay. Unknown or changed patches must stop
# the candidate unless the shared policy proves they are in upstream.
policy = json.loads((Path(source) / ".github/el10-daily-stable-policy.yml").read_text())
if major != "10":
    policy["supplemental_build_requires"].append({
        "package": "snappy-devel",
        "reason": "The current upstream build probes Snappy for optional compression.",
    })
if major in {"9", "10"}:
    policy["supplemental_main_files"].append({
        "path": "%{_docdir}/rsyslog/COPYING.BSD-3-Clause",
        "entry": "%license %{_docdir}/rsyslog/COPYING.BSD-3-Clause",
        "anchor": "%{_sbindir}/rsyslogd",
        "reason": "Current upstream installs this license in the base package doc directory.",
    })
Path(output).write_text(json.dumps(policy), encoding="utf-8")
PY

{
    printf 'Mock target: %s\n' "$config"
    printf 'AlmaLinux source archive: %s\n' "$mirror"
    printf 'Source RPM SHA-256: %s\nCandidate EVR: %s\n' "$BASELINE_SHA256" "$expected"
    rpm -q mock mock-core-configs
} > "$result/build-inputs.txt"

export RSYSLOG_UPSTREAM_COMMIT_INDEX="$job/upstream-index"
bash "$helper" prepare-sources \
    "$baseline" "$job/source.tar.gz" "$job/prepared" "$job/policy.json" \
    "$source/.github/daily-stable-package-features.yml" "$VERSION" "$RELEASE"

# Do not share Mock roots with other work. Each invocation runs in its own
# disposable hosted container. Save logs even if the build fails partway.
bash "$helper" build-package \
    "$job/prepared" "$config" "$result/packages" "$result/mock-build.log" "$expected" "$arch" \
    || {
        rc=$?
        if [[ -f "$result/packages/rpms/build.log" ]]; then
            tail -n 100 "$result/packages/rpms/build.log" >&2
        fi
        exit "$rc"
    }

shopt -s nullglob
rpms=("$result"/packages/rpms/*."$arch".rpm "$result"/packages/rpms/*.noarch.rpm)
[[ "${#rpms[@]}" -gt 0 ]]
owner=
modules=0
stage="$job/install"
mkdir -p "$stage"
required=(rsyslog rsyslog-gssapi rsyslog-full rsyslog-omhttp)
declare -A present=()
install_args=()
for rpm_file in "${rpms[@]}"; do
    IFS=$'\t' read -r name evr package_arch < <(
        rpm -qp --qf '%{NAME}\t%{VERSION}-%{RELEASE}\t%{ARCH}\n' "$rpm_file"
    )
    [[ "$evr" == "$expected" ]]
    [[ "$package_arch" == "$arch" || "$package_arch" == noarch ]]
    if rpm -qpl "$rpm_file" | grep -E '/lmnsd_gssapi\.so$' > /dev/null; then
        owner="$name"
        modules=$((modules + 1))
    fi
    case "$name" in
        rsyslog|rsyslog-gssapi|rsyslog-openssl|rsyslog-gnutls|rsyslog-full|\
        rsyslog-omhttp|rsyslog-omotel|rsyslog-omazuredce)
            cp "$rpm_file" "$stage/"
            install_args+=("/tmp/epel-candidate/$(basename "$rpm_file")")
            present["$name"]=1
            ;;
    esac
    printf '%s\t%s\t%s\n' "$name" "$evr" "$package_arch"
done > "$result/package-inventory.tsv"
[[ "$modules" -eq 1 && "$owner" == rsyslog-gssapi ]]
for name in "${required[@]}"; do
    [[ -n "${present[$name]:-}" ]]
done

installed_evr() {
    mock -q -r "$config" --chroot -- rpm -q --qf '%{VERSION}-%{RELEASE}\n' rsyslog | tail -n 1
}

for scenario in clean native-upgrade; do
    mock -r "$config" --clean
    mock -r "$config" --init
    mock -r "$config" --install dnf
    mock -r "$config" --copyin "$stage" /tmp/epel-candidate
    mock -r "$config" --copyin "$smoke" /tmp/epel-package-smoke.sh
    if [[ "$scenario" == native-upgrade ]]; then
        mock -r "$config" --chroot -- dnf -y install rsyslog rsyslog-gssapi
        installed="$(installed_evr)"
        [[ -n "$installed" && "$installed" != "$expected" ]]
        printf '%s\t%s\n' "native-installed" "$installed" >> "$result/install-verification.tsv"
        mock -r "$config" --chroot -- dnf -y upgrade \
            "/tmp/epel-candidate/rsyslog-$expected.$arch.rpm" \
            "/tmp/epel-candidate/rsyslog-gssapi-$expected.$arch.rpm"
        [[ "$(installed_evr)" == "$expected" ]]
    fi
    # Ask DNF to solve the exact RPM transaction; unsigned files are
    # intentionally accepted only as local arguments in this disposable pilot.
    mock -r "$config" --chroot -- dnf -y install "${install_args[@]}"
    [[ "$(installed_evr)" == "$expected" ]]
    installed_owner="$(mock -q -r "$config" --chroot -- \
        rpm -qf --qf '%{NAME}\n' /usr/lib64/rsyslog/lmnsd_gssapi.so | tail -n 1)"
    [[ "$installed_owner" == rsyslog-gssapi ]]
    mock -r "$config" --chroot -- /bin/bash /tmp/epel-package-smoke.sh
    printf '%s\t%s\n' "$scenario" "$expected" >> "$result/install-verification.tsv"
done
