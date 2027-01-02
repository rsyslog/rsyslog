#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# YAML companion of mmjsontransform-overwriteonconflict.sh: with
# overwriteOnConflict set to "on" through the YAML frontend, the output
# replaces the input itself, the later value replaces an incompatible
# one, in both orders, an output in $/ is accepted, and an output that is
# an array element is refused.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
include(file="'${RSYSLOG_DYNNAME}'.yaml")

if $msg contains "msgnum:" then {
	if $msg contains "msgnum:00000000:" then
		set $.ret = parse_json("{ \"a\": 1, \"a.b\": 2 }", "\$!");
	else
		set $.ret = parse_json("{ \"a.b\": 2, \"a\": 1 }", "\$!");
	call main
}
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: string
    string: "%$!%|%$/%\n"

rulesets:
  - name: main
    actions:
      - type: mmjsontransform
        input: "$!"
        output: "$!"
        overwriteOnConflict: "on"
      - type: mmjsontransform
        input: "$!"
        output: "$/glob"
        overwriteOnConflict: "on"
      - type: mmjsontransform
        input: "$!"
        output: "$!l[0]"
        overwriteOnConflict: "on"
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
        template: outfmt
YAMLEOF
sed -i -e "s|\${RSYSLOG_OUT_LOG}|${RSYSLOG_OUT_LOG}|g" "${RSYSLOG_DYNNAME}.yaml"
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "b": 2 } }|{ "glob": { "a": { "b": 2 } } }
{ "a": 1 }|{ "glob": { "a": 1 } }'
cmp_exact
content_check "mmjsontransform: output '\$!l[0]' is an array element, which is not supported with" "$RSYSLOG_DYNNAME.started"
exit_test
