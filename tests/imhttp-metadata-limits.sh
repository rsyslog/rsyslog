#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A request with 65 query pairs must still succeed. The metadata must retain
# the first 64 pairs and omit the extra one. The port file signals readiness.
# The yaml- companion runs the same scenario with USE_YAML=yes.
. ${srcdir:=.}/diag.sh init
check_command_available python3
if [ "${USE_YAML:-no}" = "yes" ]; then
	require_yaml_support
	generate_conf --yaml-only
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../contrib/imhttp/.libs/imhttp"'
	add_yaml_conf '    ports: "0"'
	add_yaml_conf '    listenPortFileName: "'$RSYSLOG_DYNNAME'.port"'
	add_yaml_conf 'templates:'
	add_yaml_conf '  - name: meta'
	add_yaml_conf '    type: string'
	add_yaml_conf '    string: "%$!metadata%\n"'
	add_yaml_conf 'inputs:'
	add_yaml_conf '  - type: imhttp'
	add_yaml_conf '    endpoint: "/post"'
	add_yaml_conf '    ruleset: "capture"'
	add_yaml_conf '    addmetadata: "on"'
	add_yaml_conf 'rulesets:'
	add_yaml_conf '  - name: capture'
	add_yaml_conf '    script: |'
	add_yaml_conf '      action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="meta")'
else
	generate_conf
	add_conf '
module(load="../contrib/imhttp/.libs/imhttp" ports="0"
       listenPortFileName="'$RSYSLOG_DYNNAME'.port")
template(name="meta" type="string" string="%$!metadata%\n")
ruleset(name="capture") {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="meta")
}
input(type="imhttp" endpoint="/post" ruleset="capture" addmetadata="on")
'
fi
startup
assign_file_content port "$RSYSLOG_DYNNAME.port"
printf -v query 'name%d=value&' {1..65}
curl -fsS --data 'record' "http://127.0.0.1:$port/post?${query%&}" || error_exit 1
shutdown_when_empty
wait_shutdown
"$PYTHON" - "$RSYSLOG_OUT_LOG" <<'PY' || error_exit 1
import json
import sys

with open(sys.argv[1]) as output:
    metadata = json.load(output)
assert metadata["queryparams"] == {"name%d" % i: "value" for i in range(1, 65)}, metadata
PY
exit_test
