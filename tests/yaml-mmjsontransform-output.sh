#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# YAML companion of mmjsontransform-output-tree.sh, -output-parent.sh and
# -output-global.sh: an output in $. is written there, the missing parents
# of an output are created, and an output in $/ is refused.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
include(file="'${RSYSLOG_DYNNAME}'.yaml")

if $msg contains "msgnum:" then {
	set $!in!a.b = 1;
	call main
}
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: string
    string: "%$.doc%|%$!%\n"

rulesets:
  - name: main
    actions:
      - type: mmjsontransform
        input: "$!in"
        output: "$.doc"
      - type: mmjsontransform
        input: "$!in"
        output: "$!x!y"
      - type: mmjsontransform
        input: "$!in"
        output: "$/glob"
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
        template: outfmt
YAMLEOF
sed -i -e "s|\${RSYSLOG_OUT_LOG}|${RSYSLOG_OUT_LOG}|g" "${RSYSLOG_DYNNAME}.yaml"
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "b": 1 } }|{ "in": { "a.b": 1 }, "x": { "y": { "a": { "b": 1 } } } }'
cmp_exact
content_check "mmjsontransform: output '\$/glob' is a global variable, which is only supported with" "$RSYSLOG_DYNNAME.started"
exit_test
