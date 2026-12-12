#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# YAML companion of mmjsontransform-reportfailures.sh: reportFailures set
# to "off" through the YAML frontend logs no error for an input that is not
# an object. The second message checks that the action still transforms.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
include(file="'${RSYSLOG_DYNNAME}'.yaml")

if $msg contains "msgnum:" then {
	if $msg contains "msgnum:00000000:" then
		set $!in = "s";
	else
		set $.ret = parse_json("{ \"c.d\": 2 }", "\$!in");
	call main
}
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: string
    string: "%$!%\n"

rulesets:
  - name: main
    actions:
      - type: mmjsontransform
        input: "$!in"
        output: "$!out"
        reportFailures: "off"
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
        template: outfmt
YAMLEOF
sed -i -e "s|\${RSYSLOG_OUT_LOG}|${RSYSLOG_OUT_LOG}|g" "${RSYSLOG_DYNNAME}.yaml"
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "in": "s" }
{ "in": { "c.d": 2 }, "out": { "c": { "d": 2 } } }'
cmp_exact
check_not_present "mmjsontransform:" "$RSYSLOG_DYNNAME.started"
exit_test
