#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Selecting the zstd driver with compression disabled must leave output
# plain and allow shutdown without loading a compression context.
# yaml-zstd-plain.sh runs the same with the YAML frontend.
. "${srcdir:=.}/diag.sh" init
generate_conf
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "builtin:omfile"
    compression.driver: zstd

templates:
  - name: out
    type: string
    string: "%msg:F,58:2%\\n"

rulesets:
  - name: rs
    actions:
      - type: omfile
        file: "$RSYSLOG_OUT_LOG"
        template: out
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="builtin:omfile" compression.driver="zstd")
template(name="out" type="string" string="%msg:F,58:2%\n")
ruleset(name="rs") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
'
fi
add_conf '
local4.* call rs
'
startup
injectmsg 1 1
shutdown_when_empty
wait_shutdown
export EXPECTED=00000001
cmp_exact
exit_test
