#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# A few overlapping candidates still allow recovery. Repeated incomplete
# comments consume the scan budget before a later object. Check the exact
# decisions instead of measuring wall time on a shared CI worker.
# With MMJSONPARSE_BUDGET_YAML=1 the same scenario runs with the action,
# ruleset and template included from YAML (see yaml-mmjsonparse-find-json-budget.sh).
. "${srcdir:=.}/diag.sh" init
if [ "${MMJSONPARSE_BUDGET_YAML:-0}" = 1 ]; then
	generate_conf
	add_conf '
module(load="../plugins/mmjsonparse/.libs/mmjsonparse")
include(file="'${RSYSLOG_DYNNAME}'.yaml")
local4.* call main
'
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
templates:
  - name: result
    type: string
    string: "%parsesuccess%\\n"

rulesets:
  - name: main
    statements:
      - type: mmjsonparse
        mode: find-json
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
        template: result
YAMLEOF
else
	generate_conf
	add_conf '
module(load="../plugins/mmjsonparse/.libs/mmjsonparse")
template(name="result" type="string" string="%parsesuccess%\n")
local4.* {
    action(type="mmjsonparse" mode="find-json")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="result")
}
'
fi
startup
injectmsg_literal '<167>Jan 16 16:57:54 host tag: {bad {"ok":1}'
injectmsg_literal '<167>Jan 16 16:57:54 host tag: {/* {/* {/* {/* {/* {/* {/* {/* {"ok":2}'
injectmsg_literal '<167>Jan 16 16:57:54 host tag: {"ok":3}'
shutdown_when_empty
wait_shutdown
export EXPECTED='OK
FAIL
OK'
cmp_exact
exit_test
