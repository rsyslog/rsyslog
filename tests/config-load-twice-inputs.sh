#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The common inputs impstats, imudp, imfile and imptcp declare that their
# config can be loaded while another config runs (config reload,
# sFEATURERepeatableConfigLoad). This test checks what that promise needs:
#
# Part 1: a config with all four modules (module parameters, inputs, legacy
# $ settings and legacy listeners) loads three more times, detached, with
# the same result, summary and messages as the first load, and each detached
# load is freed again without touching process state. A detached config is
# never activated: freeing it must use that config, not the running one
# (impstats used the running one and crashed on a NULL pointer here).
#
# Part 2: legacy $ settings of these modules live in module variables, not
# in the config. A reload must not inherit them from the earlier config.
# The first config binds legacy imfile and imptcp listeners to a ruleset
# that only it defines ($InputFileBindRuleset, $InputPTCPServerBindRuleset).
# The reload config defines legacy listeners without a binding and has no
# such ruleset.
# Oracle: all three reloads of it load cleanly (-9 = result of a validation
# run) and emit no "ruleset ... not found" message. An inherited binding
# makes the reload look up the missing ruleset and complain (imfile kept
# $InputFileBindRuleset from one config to the next; imptcp dropped it, but
# leaked it, which the sanitizer lanes see).
# No message is processed.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh
require_plugin impstats
require_plugin imudp
require_plugin imfile
require_plugin imptcp

mkdir -p "${RSYSLOG_DYNNAME}.spool"
touch "${RSYSLOG_DYNNAME}.input.a" "${RSYSLOG_DYNNAME}.input.b"

generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/impstats/.libs/impstats" interval="300" format="json"
       log.file="'$(pwd)'/'${RSYSLOG_DYNNAME}'.stats.log" log.syslog="off")
module(load="../plugins/imudp/.libs/imudp" batchSize="16")
module(load="../plugins/imfile/.libs/imfile" mode="polling" pollingInterval="5")
module(load="../plugins/imptcp/.libs/imptcp" threads="2")

input(type="imudp" port="0" ruleset="r1")
input(type="imfile" file="'$(pwd)'/'${RSYSLOG_DYNNAME}'.input.a" tag="a:" ruleset="r1")
input(type="imptcp" port="0" listenPortFileName="'${RSYSLOG_DYNNAME}'.ptcp_port" ruleset="r1")

ruleset(name="r1") {
	action(type="omfile" file="'$(pwd)'/'${RSYSLOG_DYNNAME}'.r1.log")
}
ruleset(name="onlyInFirst") {
	action(type="omfile" file="'$(pwd)'/'${RSYSLOG_DYNNAME}'.first.log")
}

$InputFileName '$(pwd)'/'${RSYSLOG_DYNNAME}'.input.b
$InputFileTag b:
$InputFileStateFile state-b
$InputFileBindRuleset onlyInFirst
$InputRunFileMonitor
$InputPTCPServerBindRuleset onlyInFirst
$InputPTCPServerInputName legacyptcp
$InputPTCPServerRun 0
*.* '$(pwd)'/'${RSYSLOG_OUT_LOG}'
'
load_twice_check "${TESTCONF_NM}.conf"

# part 2: the reload config, with legacy listeners but no binding
sed -n '1,/end of testbench instrumentation part/p' "${TESTCONF_NM}.conf" >"${RSYSLOG_DYNNAME}.reload.conf"
cat >>"${RSYSLOG_DYNNAME}.reload.conf" <<CONF_EOF
global(workDirectory="${RSYSLOG_DYNNAME}.spool")
module(load="../plugins/imfile/.libs/imfile")
module(load="../plugins/imptcp/.libs/imptcp")
\$InputFileName $(pwd)/${RSYSLOG_DYNNAME}.input.b
\$InputFileTag b:
\$InputFileStateFile state-b
\$InputRunFileMonitor
\$InputPTCPServerRun 0
*.* $(pwd)/${RSYSLOG_OUT_LOG}
CONF_EOF

dev_reload_run "${TESTCONF_NM}.conf" 3 "${RSYSLOG_DYNNAME}.reload.conf"
log="${LT_LOG}"
for i in 1 2 3; do
	dev_reload_check_detached "$i"
	if ! grep -q "^rsyslogd: dev: reload $i result -9$" "${log}"; then
		echo "FAIL: reload $i did not load cleanly"
		error_exit 1
	fi
	dev_reload_msgs "$i" "${RSYSLOG_DYNNAME}.msgs$i"
	# an inherited legacy ruleset binding names the first config's ruleset
	check_not_present "onlyInFirst" "${RSYSLOG_DYNNAME}.msgs$i"
done
exit_test
