#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A config loaded after another one in the same process (config reload)
# must not inherit legacy $ settings of the earlier config. Legacy settings
# are kept in module or core variables, not in the config, so each load must
# start them from the defaults (repeatable config load, milestone M2.5 of the
# config reload work).
# Setup: the first config sets legacy $Action... defaults (resume interval,
# exec-only-when-previous-is-suspended, exec-once interval, repeated message
# text) and omfile legacy defaults for the actions after them. The reload
# config (RSYSLOG_DEV_RELOAD_CONF) has the testbench part and one plain
# file action, without any legacy setting.
# Oracle: each of three reloads of that config prints the same per-action
# settings as a separate run that loads it as its first config, and loads
# cleanly (-9 = result of a validation run). Without the per-load reset, the
# reload actions carry the first config's values. Three reloads also catch
# leftovers of a reload in the next one.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh

generate_conf
add_conf '
$template legacyOnlyInFirst,"first: %msg%\n"
$ActionFileDefaultTemplate legacyOnlyInFirst
$FileCreateMode 0600
$ActionResumeInterval 77
$RepeatedMsgContainsOriginalMsg on
$ActionExecOnlyOnceEveryInterval 10
*.* '"$(pwd)"'/'${RSYSLOG_DYNNAME}'.a.log
$ActionExecOnlyWhenPreviousIsSuspended on
*.* '"$(pwd)"'/'${RSYSLOG_DYNNAME}'.a2.log
'
# the reload config: the testbench part of the first config plus a plain
# file action
sed -n '1,/end of testbench instrumentation part/p' "${TESTCONF_NM}.conf" >"${RSYSLOG_DYNNAME}.reload.conf"
cat >>"${RSYSLOG_DYNNAME}.reload.conf" <<CONF_EOF
*.* $(pwd)/${RSYSLOG_DYNNAME}.b.log
CONF_EOF

# reference: the reload config as the first config of a run
dev_reload_run "${RSYSLOG_DYNNAME}.reload.conf" 1
mv "${LT_LOG}" "${RSYSLOG_DYNNAME}.ref.log"

dev_reload_run "${TESTCONF_NM}.conf" 3 "${RSYSLOG_DYNNAME}.reload.conf"
log="${LT_LOG}"
for i in 1 2 3; do
	dev_reload_check_detached "$i"
	if ! grep -q "^rsyslogd: dev: reload $i result -9$" "${log}"; then
		echo "FAIL: reload $i did not load cleanly"
		error_exit 1
	fi
	dev_reload_check_actions "${RSYSLOG_DYNNAME}.ref.log" "first load" "${log}" "reload $i"
done
exit_test
