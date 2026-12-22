#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# Package inventory for a daily-stable rollout target.
#
# Runs inside a pristine distribution container (as root) and reports, for
# the distribution's own repositories, which version of each library that
# rsyslog or its optional modules build against is available, plus the
# distribution's rsyslog binary and source package.  The result answers the
# rollout questions "can this target use distribution libraries only?" and
# "is there a native source package to rebase on?".  It never installs a
# package from outside the distribution and never publishes anything.
#
# Usage: package-inventory.sh <target-label> <output.tsv>
#
# Output: tab-separated lines
#   target  arch  family  item  query  status  version  origin
# status is "available", "missing" or "error".  item is the logical name
# (for example "librelp"); query is the distribution package name asked for.
#
# Optional distribution add-on repositories (EPEL, CRB/PowerTools) are
# enabled on EL-family targets so the inventory shows what the distribution
# ecosystem offers; origin names the repository that provides a package.

set -u

target="${1:?usage: package-inventory.sh <target-label> <output.tsv>}"
output="${2:?usage: package-inventory.sh <target-label> <output.tsv>}"

arch="$(uname -m)"
: > "$output"

emit() {
	# item query status version origin
	printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' \
		"$target" "$arch" "$family" "$1" "$2" "$3" "${4:--}" "${5:--}" >> "$output"
}

retry() {
	n=0
	until "$@"; do
		n=$((n + 1))
		if [ "$n" -ge 3 ]; then
			return 1
		fi
		sleep $((n * 10))
	done
}

# Logical item -> package name per family.  Development packages are queried
# because they are what a package build needs; a missing -dev/-devel package
# means the module cannot be built from distribution packages alone.
items() {
	case "$family" in
	deb)
		cat <<'EOF'
rsyslog rsyslog
libestr libestr-dev
libfastjson libfastjson-dev
liblognorm liblognorm-dev
librelp librelp-dev
liblogging liblogging-stdlog-dev
librdkafka librdkafka-dev
qpid-proton libqpid-proton-core10-dev libqpid-proton11-dev libqpid-proton-dev
hiredis libhiredis-dev
libmaxminddb libmaxminddb-dev
civetweb libcivetweb-dev
mongo-c-driver libmongoc-dev
libnet libnet1-dev
czmq libczmq-dev
libdbi libdbi-dev
net-snmp libsnmp-dev
libgrok libgrok-dev
librabbitmq librabbitmq-dev
libcurl libcurl4-openssl-dev
yaml libyaml-dev
EOF
		;;
	rpm | zypper)
		cat <<'EOF'
rsyslog rsyslog
libestr libestr-devel
libfastjson libfastjson-devel
liblognorm liblognorm-devel
librelp librelp-devel
liblogging liblogging-devel
librdkafka librdkafka-devel
qpid-proton qpid-proton-c-devel
hiredis hiredis-devel
libmaxminddb libmaxminddb-devel
civetweb civetweb-devel
mongo-c-driver mongo-c-driver-devel libmongoc-devel
libnet libnet-devel
czmq czmq-devel
libdbi libdbi-devel
net-snmp net-snmp-devel
libgrok grok-devel
librabbitmq librabbitmq-devel
libcurl libcurl-devel
yaml libyaml-devel
EOF
		;;
	apk)
		cat <<'EOF'
rsyslog rsyslog
libestr libestr-dev
libfastjson libfastjson-dev
liblognorm liblognorm-dev
librelp librelp-dev
liblogging liblogging-dev
librdkafka librdkafka-dev
qpid-proton qpid-proton-dev
hiredis hiredis-dev
libmaxminddb libmaxminddb-dev
civetweb civetweb-dev
mongo-c-driver mongo-c-driver-dev
libnet libnet-dev
czmq czmq-dev
libdbi libdbi-dev
net-snmp net-snmp-dev
libgrok grok-dev
librabbitmq rabbitmq-c-dev
libcurl curl-dev
yaml yaml-dev
EOF
		;;
	esac
}

# --- per-family setup and query ----------------------------------------

setup_deb() {
	export DEBIAN_FRONTEND=noninteractive
	# Source indexes are needed to report the native rsyslog source package.
	for f in /etc/apt/sources.list.d/*.sources; do
		[ -e "$f" ] || continue
		sed -i 's/^Types: deb$/Types: deb deb-src/' "$f"
	done
	if [ -f /etc/apt/sources.list ]; then
		sed -n 's/^deb[[:space:]]\{1,\}/deb-src /p' /etc/apt/sources.list \
			> /etc/apt/sources.list.d/inventory-deb-src.list
	fi
	retry apt-get update -qq
}

query_deb() {
	cand="$(apt-cache policy "$1" 2>/dev/null | awk '/Candidate:/ {print $2; exit}')"
	if [ -n "$cand" ] && [ "$cand" != "(none)" ]; then
		echo "$cand"
		return 0
	fi
	return 1
}

source_deb() {
	apt-cache showsrc --only-source rsyslog 2>/dev/null |
		awk '/^Version:/ {print $2}' | sort -V | tail -n 1
}

setup_rpm() {
	if command -v dnf5 >/dev/null 2>&1; then
		qf='%{evr}|%{repoid}\n'
	else
		qf='%{evr}|%{repoid}'
	fi
	# shellcheck source=/dev/null
	. /etc/os-release
	el_addons=
	case "${ID:-}:${VERSION_ID:-}" in
	rocky:8* | almalinux:8* | centos:8* | rhel:8*)
		el_addons="epel powertools"
		dnf -y -q install dnf-plugins-core epel-release >/dev/null 2>&1
		dnf config-manager --set-enabled powertools >/dev/null 2>&1
		;;
	rocky:* | almalinux:* | centos:* | rhel:* | ol:*)
		el_addons="epel crb"
		dnf -y -q install dnf-plugins-core epel-release >/dev/null 2>&1
		dnf config-manager --set-enabled crb >/dev/null 2>&1 ||
			dnf config-manager setopt crb.enabled=1 >/dev/null 2>&1
		;;
	esac
	retry dnf -q makecache
}

# The report claims EL targets include EPEL and CRB/PowerTools.  If one of
# them could not be enabled, its packages would silently show as missing,
# so record an explicit error instead.
check_rpm_addons() {
	[ -n "${el_addons:-}" ] || return 0
	enabled="$(dnf -q repolist --enabled 2>/dev/null | awk 'NR > 1 {print tolower($1)}')"
	for repo in $el_addons; do
		if ! printf '%s\n' "$enabled" | grep -qx "$repo"; then
			emit setup - error "add-on repository $repo is not enabled; its packages show as missing" -
		fi
	done
}

query_rpm() {
	r="$(dnf -q repoquery --latest-limit 1 --qf "$qf" "$1" 2>/dev/null | head -n 1)"
	[ -n "$r" ] || return 1
	echo "$r"
}

source_rpm() {
	if command -v dnf5 >/dev/null 2>&1; then
		dnf -q repoquery --latest-limit 1 --qf '%{sourcerpm}\n' rsyslog 2>/dev/null | head -n 1
	else
		dnf -q repoquery --latest-limit 1 --qf '%{sourcerpm}' rsyslog 2>/dev/null | head -n 1
	fi
}

setup_zypper() {
	# Optional repositories (for example the openh264 codec repository) may
	# be unreachable; that must not hide the main repositories.  The sanity
	# query below decides whether usable metadata exists.
	zypper -n -q refresh || true
}

query_zypper() {
	zypper -n -x search -s --match-exact -t package "$1" 2>/dev/null |
		grep -v 'repository="(System Packages)"' |
		sed -n 's/.*edition="\([^"]*\)".*repository="\([^"]*\)".*/\1|\2/p' |
		head -n 1 | grep . || return 1
}

source_zypper() {
	zypper -n -x search -s --match-exact -t package rsyslog 2>/dev/null |
		sed -n 's/.*edition="\([^"]*\)".*/rsyslog-\1 (binary)/p' | head -n 1
}

setup_apk() {
	retry apk update -q
}

query_apk() {
	# "apk policy" prints "<name> policy:" then "  <version>:" lines followed
	# by indented repository URLs; the first version listed is the candidate.
	apk policy "$1" 2>/dev/null | awk '
		/^  [^ ].*:$/ && !v { v = $1; sub(/:$/, "", v); next }
		v && /^    / && !o { o = $1 }
		END { if (v) print v "|" o; else exit 1 }'
}

source_apk() {
	v="$(query_apk rsyslog | cut -d'|' -f1)"
	[ -n "$v" ] && echo "rsyslog-$v (aports)"
}

# --- main ---------------------------------------------------------------

if command -v apt-get >/dev/null 2>&1; then
	family=deb
elif command -v dnf >/dev/null 2>&1 || command -v dnf5 >/dev/null 2>&1; then
	family=rpm
elif command -v zypper >/dev/null 2>&1; then
	family=zypper
elif command -v apk >/dev/null 2>&1; then
	family=apk
else
	family=unknown
	emit setup - error "no supported package manager" -
	exit 1
fi

if ! "setup_$family"; then
	emit setup - error "repository metadata refresh failed" -
	exit 1
fi

# A package manager can finish its refresh with skipped or unreachable
# repositories and then report every package as missing.  Every target ships
# a "make" package that minimal images do not preinstall, so failing to find
# it means the repository metadata is unusable.
if ! "query_$family" make >/dev/null; then
	emit setup - error "no usable repository metadata (sanity package make not found)" -
	exit 1
fi

if [ "$family" = rpm ]; then
	check_rpm_addons
fi

if [ -r /etc/os-release ]; then
	# shellcheck source=/dev/null
	. /etc/os-release
	emit os-release - available "${PRETTY_NAME:-unknown}" -
fi

items | while read -r item queries; do
	found=0
	for q in $queries; do
		if r="$("query_$family" "$q")"; then
			version="${r%%|*}"
			origin="-"
			case "$r" in *"|"*) origin="${r#*|}" ;; esac
			emit "$item" "$q" available "$version" "$origin"
			found=1
			break
		fi
	done
	if [ "$found" -eq 0 ]; then
		emit "$item" "$queries" missing - -
	fi
done

src="$("source_$family" || true)"
if [ -n "$src" ]; then
	emit rsyslog-source rsyslog available "$src" -
else
	emit rsyslog-source rsyslog missing - -
fi

cat "$output"
