#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Verify candidate RPMs in a disposable matching AlmaLinux OCI container.
set -euo pipefail

scenario="$1"
expected="$2"
major="$3"
case "$scenario" in clean|native-upgrade) ;; *) exit 2 ;; esac
case "$major" in 8) supplemental_repo=powertools ;; 9|10) supplemental_repo=crb ;; *) exit 2 ;; esac
[[ "$expected" =~ ^8\.[0-9]{4}\.[1-9][0-9]?-[1-9][0-9]*\.el$major$ ]]
# shellcheck source=/dev/null
. /etc/os-release
[[ "$ID" == almalinux && "${VERSION_ID%%.*}" == "$major" ]]
[[ "$(uname -m)" == x86_64 ]]

base="/candidate/rsyslog-$expected.x86_64.rpm"
gssapi="/candidate/rsyslog-gssapi-$expected.x86_64.rpm"
test -f "$base" && test -f "$gssapi"

dnf -y install epel-release
dnf --enablerepo="$supplemental_repo" repolist
if rpm -q rsyslog; then
    echo "Expected a clean AlmaLinux image without rsyslog" >&2
    exit 1
fi

if [[ "$scenario" == native-upgrade ]]; then
    dnf -y --enablerepo="$supplemental_repo" install rsyslog rsyslog-gssapi
    original="$(rpm -q --qf '%{VERSION}-%{RELEASE}' rsyslog)"
    [[ -n "$original" && "$original" != "$expected" ]]
    # The candidate must be newer, so an exact local RPM install is an upgrade.
    # Restrict the values to normal RPM EVR characters before the Lua expression.
    [[ "$original" =~ ^[A-Za-z0-9._+~:-]+$ ]]
    [[ "$(rpm --eval "%{lua:print(rpm.vercmp('$expected', '$original'))}")" == 1 ]]
    echo "Native package before upgrade: $original"
fi

# Resolve the whole candidate set in one transaction on both paths. In the
# upgrade case the native base and GSSAPI are already installed, so DNF upgrades
# them; newly required exact-version siblings (such as omhttp) must also be
# offered in this same transaction. Distro/EPEL signature checks remain enabled.
dnf -y --enablerepo="$supplemental_repo" install /candidate/*.rpm
[[ "$(rpm -q --qf '%{VERSION}-%{RELEASE}' rsyslog)" == "$expected" ]]
[[ "$(rpm -qf --qf '%{NAME}' /usr/lib64/rsyslog/lmnsd_gssapi.so)" == rsyslog-gssapi ]]
for f in /candidate/*.rpm; do
    name="$(rpm -qp --qf '%{NAME}' "$f")"
    [[ "$(rpm -q --qf '%{VERSION}-%{RELEASE}' "$name")" == "$expected" ]]
done
bash /checks/package-feature-smoke.sh
printf 'EPEL-%s x86_64 %s passed (%s)\n' "$major" "$scenario" "$expected"
