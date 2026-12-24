#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Verify YAML support and that every module of the installed package profiles
# loads.
#
# The rsyslog-standard and rsyslog-full packages of a target with resolved
# profiles list the modules they cover below /usr/share/rsyslog/profiles.  When
# such lists are installed, each named module must load in a config check: this
# is the oracle that a profile's promise holds on the target.  Targets without
# these lists (RPM targets that have not opted in to the add-on packages) check
# the fixed set that every profile has carried since the first archive builds.
# RSYSLOG_SMOKE_MODULES overrides both.
set -euo pipefail

rsyslogd_bin="${RSYSLOGD_BIN:-rsyslogd}"
module_args=()
if [ -n "${RSYSLOG_MODULE_PATH:-}" ]; then
	module_args=(-M "$RSYSLOG_MODULE_PATH")
fi

tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT

cat > "$tmp_dir/base.yaml" <<'EOF'
version: 2
global:
  preserveFQDN: "off"
rulesets:
  - name: main
    script: |
      action(type="omfile" file="/dev/null")
EOF

"$rsyslogd_bin" -N1 -f "$tmp_dir/base.yaml" "${module_args[@]}"

profile_dir="${RSYSLOG_PROFILE_DIR:-/usr/share/rsyslog/profiles}"
modules=(lmnsd_ossl lmnsd_gtls omhttp omotel omazuredce)
if [ -n "${RSYSLOG_SMOKE_MODULES:-}" ]; then
	read -r -a modules <<< "$RSYSLOG_SMOKE_MODULES"
elif compgen -G "$profile_dir/*.modules" > /dev/null; then
	mapfile -t modules < <(sort -u "$profile_dir"/*.modules)
fi
[ "${#modules[@]}" -gt 0 ] || { echo "no modules to check" >&2; exit 1; }

for module in "${modules[@]}"; do
	case "$module" in
		*[!A-Za-z0-9_-]*|'') echo "invalid module name: $module" >&2; exit 1 ;;
	esac
	echo "checking that $module loads"
	cat > "$tmp_dir/$module.yaml" <<EOF
version: 2
modules:
  - load: $module
rulesets:
  - name: main
    script: |
      action(type="omfile" file="/dev/null")
EOF
	"$rsyslogd_bin" -N1 -f "$tmp_dir/$module.yaml" "${module_args[@]}"
done
