#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Print the calendar EVR used by RPM Daily candidate workflows.
set -euo pipefail

release_suffix="$1"
dist_suffix="$2"
build_date="${RSYSLOG_BUILD_DATE:-$(date -u +%Y%m%d)}"
if ! [[ "$build_date" =~ ^[0-9]{8}$ ]]; then
    echo "ERROR: RSYSLOG_BUILD_DATE must use YYYYMMDD" >&2
    exit 1
fi

iso="${build_date:0:4}-${build_date:4:2}-${build_date:6:2}"
helper="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/daily-version.py"
version="$(python3 "$helper" version "$iso")"
revision="$(python3 "$helper" revision "${GITHUB_RUN_NUMBER:-1}" \
    "${GITHUB_RUN_ATTEMPT:-1}")"
release="${revision}.adiscon1${release_suffix}"
expected_evr="${version}-${release}${dist_suffix}"

printf '%s\n' "$expected_evr"
if [ -n "${GITHUB_OUTPUT:-}" ]; then
    {
        printf 'version=%s\n' "$version"
        printf 'release=%s\n' "$release"
        printf 'expected_evr=%s\n' "$expected_evr"
        printf 'archive_date=%s\n' "$iso"
    } >> "$GITHUB_OUTPUT"
fi
