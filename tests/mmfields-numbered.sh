#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# mmfields stores the split fields under numbered keys (f1, f2, ...).
# Each message gets a fresh object, so the second field of every message
# must be that message's own value, in input order. With separator ":" the
# testbench message "<pri>msgnum:NNNNNNNN:" yields the message number as f2.
# The oracle is the exact output file after synchronized shutdown.
# With MMFIELDS_TEST_YAML=1 (yaml-mmfields-numbered.sh) the mmfields action
# and its separator parameter are configured through the YAML frontend.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../plugins/mmfields/.libs/mmfields")
template(name="out" type="string" string="%$!f2%\n")
'
if [ "${MMFIELDS_TEST_YAML:-0}" = 1 ]; then
	require_yaml_support
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
rulesets:
  - name: splitFields
    actions:
      - type: mmfields
        separator: ":"
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
        template: out
YAMLEOF
	add_conf 'include(file="'${RSYSLOG_DYNNAME}'.yaml")'
else
	add_conf '
ruleset(name="splitFields") {
 action(type="mmfields" separator=":")
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}'
fi
add_conf '
if $msg contains "msgnum:" then {
 call splitFields
}
'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown
EXPECTED='00000000
00000001'
cmp_exact "$RSYSLOG_OUT_LOG"
exit_test
