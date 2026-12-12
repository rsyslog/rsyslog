#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A config loaded while another one runs (config reload) may only use modules
# that declare they can be loaded again (sFEATURERepeatableConfigLoad,
# milestone M2.5 of the config reload work). Any other module is refused
# before its config code runs, with a message that a restart is needed.
# omstdout is a module without that declaration.
# Setup: the first config does not use omstdout; the reload config
# (RSYSLOG_DEV_RELOAD_CONF) loads it.
# Oracle: the first load is clean; the reload reports the error
# RS_RET_MODULE_NOT_RELOAD_CAPABLE (2472) naming the module and saying that a
# restart is required, records the module in the config (what a reload
# report will show), leaves the process state alone and is freed again.
# A normal (not detached) load of the same config still accepts omstdout:
# the reload config is checked on its own as a first config at the end.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh
require_plugin omstdout

generate_conf
add_conf '
*.* '"$(pwd)"'/'${RSYSLOG_DYNNAME}'.a.log
'
sed -n '1,/end of testbench instrumentation part/p' "${TESTCONF_NM}.conf" >"${RSYSLOG_DYNNAME}.reload.conf"
cat >>"${RSYSLOG_DYNNAME}.reload.conf" <<'CONF_EOF'
module(load="../plugins/omstdout/.libs/omstdout")
*.* :omstdout:
CONF_EOF

dev_reload_run "${TESTCONF_NM}.conf" 1 "${RSYSLOG_DYNNAME}.reload.conf"
log="${LT_LOG}"
if ! grep -q '^rsyslogd: dev: first load result -9$' "${log}"; then
	echo "FAIL: the first load was not clean"
	error_exit 1
fi
if ! grep -q "^rsyslogd: dev: reload 1: module needs a restart: .*omstdout$" "${log}"; then
	echo "FAIL: the reload config does not record the refused module"
	error_exit 1
fi
dev_reload_msgs 1 "${RSYSLOG_DYNNAME}.msgs1"
if ! grep -q "module '.*omstdout' does not support loading a new config while rsyslog is running; a restart is required" \
	"${RSYSLOG_DYNNAME}.msgs1" || ! grep -q "e/2472" "${RSYSLOG_DYNNAME}.msgs1"; then
	echo "FAIL: missing or wrong refusal message"
	error_exit 1
fi
dev_reload_check_detached 1

# the same config as the first config of a process is fine
../tools/rsyslogd -C -N1 -M"${RSYSLOG_MODDIR}" -f"${RSYSLOG_DYNNAME}.reload.conf" >"${RSYSLOG_DYNNAME}.first.log" 2>&1
cat "${RSYSLOG_DYNNAME}.first.log"
if grep -q "restart is required" "${RSYSLOG_DYNNAME}.first.log"; then
	echo "FAIL: a normal load refused the module"
	error_exit 1
fi
exit_test
