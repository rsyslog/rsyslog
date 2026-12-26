#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Loading the same RainerScript config twice in one process must give two
# equal configs (repeatable config load, milestone M2 of the config reload
# work). The config mixes the features whose load-time state used to be
# per process: legacy $ directives (registered once, written to the config
# being loaded), built-in module parameters (settable once per config), a
# dynamically loaded module with parameters, global() parameters, rulesets,
# templates, a named parser instance, include() and $IncludeConfig, and a
# lookup table. A second, small config covers $ResetConfigVariables.
# Oracle: see config-load-twice-common.sh. No message is processed.
# Finally, the object comparison of the config reload report must see a
# change the optimizer hides in a function node: a severity comparison
# inside a compound condition becomes an argument-less prifilt() whose
# predicate is its mask; changing the threshold must report the ruleset as
# changed (live-capable), not as equal.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh

mkdir -p "${RSYSLOG_DYNNAME}.inc"
cat >"${RSYSLOG_DYNNAME}.inc/a.conf" <<'CONF_EOF'
template(name="inc" type="string" string="%msg%\n")
CONF_EOF
cat >"${RSYSLOG_DYNNAME}.inc/b.conf" <<'CONF_EOF'
$template incLegacy,"%msg%\n"
CONF_EOF
cat >"${RSYSLOG_DYNNAME}.lookup.json" <<'JSON_EOF'
{"version": 1, "nomatch": "none", "type": "string", "table": [{"index": "a", "value": "b"}]}
JSON_EOF

generate_conf
add_conf '
module(load="builtin:omfile" template="RSYSLOG_FileFormat")
global(variables.caseSensitive="on")
module(load="../plugins/imtcp/.libs/imtcp" maxSessions="100")
global(maxMessageSize="8k" workDirectory="'${RSYSLOG_DYNNAME}'.spool")
$RepeatedMsgReduction on
$MainMsgQueueSize 5000
$MainMsgQueueHighWaterMark 4000
$MainMsgQueueLowWaterMark 2000
include(file="'${RSYSLOG_DYNNAME}'.inc/a.conf")
$IncludeConfig '${RSYSLOG_DYNNAME}'.inc/b.conf
lookup_table(name="lt" file="'${RSYSLOG_DYNNAME}'.lookup.json")

input(type="imtcp" port="0" listenPortFileName="'${RSYSLOG_DYNNAME}'.tcpflood_port" ruleset="r1")

ruleset(name="r1" queue.type="linkedlist") {
	set $.x = lookup("lt", $msg);
	if $msg contains "a" then {
		action(type="omfile" file="'${RSYSLOG_DYNNAME}'.a.log" template="inc")
	}
	call r2
}
parser(name="custom.rfc3164" type="pmrfc3164" force.tagEndingByColon="on")
ruleset(name="r2" parser=["custom.rfc3164", "rsyslog.rfc5424"]) {
	action(type="omfile" file="'${RSYSLOG_DYNNAME}'.b.log" template="incLegacy")
	stop
}

$ActionQueueType LinkedList
$RuleSet r3
*.* '"$(pwd)"'/'${RSYSLOG_DYNNAME}'.c.log
$RuleSet RSYSLOG_DefaultRuleset
*.* '"$(pwd)"'/'${RSYSLOG_OUT_LOG}'
'
mkdir -p "${RSYSLOG_DYNNAME}.spool"
load_twice_check "${TESTCONF_NM}.conf"

# $ResetConfigVariables also resets process-wide settings ($LocalHostName,
# $PreserveFQDN): a detached load must leave them alone. It comes before
# imtcp is loaded: in a reload, imtcp's handler for it is already
# registered but not part of the new config yet, which must not be an error. The config is kept
# separate because the directive also resets the config's template list
# (so the config defines the template its action uses afterwards).
cat >"${RSYSLOG_DYNNAME}.reset.conf" <<CONF_EOF
\$ResetConfigVariables
\$LocalHostName load-twice-host
module(load="../plugins/imtcp/.libs/imtcp")
\$template resetTpl,"%msg%\\n"
*.* $(pwd)/${RSYSLOG_DYNNAME}.reset.log;resetTpl
CONF_EOF
load_twice_check "${RSYSLOG_DYNNAME}.reset.conf"

for sev in 3 4; do
	printf 'if ($syslogseverity <= %s and $msg contains "x") then {\n\taction(type="omfile" file="%s")\n}\n' \
		"$sev" "$(pwd)/${RSYSLOG_DYNNAME}.sev.log" >"${RSYSLOG_DYNNAME}.sev$sev.conf"
done
dev_reload_run "${RSYSLOG_DYNNAME}.sev3.conf" 1 "${RSYSLOG_DYNNAME}.sev4.conf"
if ! grep -q '^rsyslogd: dev: reload 1: compared: live=1 restart=0: ruleset "RSYSLOG_DefaultRuleset" changed$' \
	"${LT_LOG}"; then
	echo "FAIL: changed severity threshold not seen by the object comparison"
	error_exit 1
fi
exit_test
