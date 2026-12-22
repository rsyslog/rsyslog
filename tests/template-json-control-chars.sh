#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# This is part of the rsyslog testbench, licensed under ASL 2.0
# Verify that option.json escapes every control character below 0x20, not
# only quote and backslash. JSON (RFC 8259) does not permit raw control
# characters inside a string; a raw newline also splits the record into two
# lines for line-based consumers. Values come from RainerScript string
# escapes, so they reach the template unchanged (no receive-side escaping).
# Oracle: the output file must match the expected bytes exactly; short forms
# (\b \f \n \r \t) where JSON defines one, \u00XX otherwise, and plain text,
# quotes and backslashes as before.
# yaml-template-json-control-chars.sh runs the same oracle with the template
# defined in YAML (TPL_JSON_CTL_YAML=1).
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
set $!short = "a\bb\x0cc\nd\re\tf";
set $!other = "x\x07y\x1bz\x1f.";
set $!mixed = "q\"\\\n/";
'
if [ "${TPL_JSON_CTL_YAML:-0}" = 1 ]; then
    # same template, defined through the YAML frontend
    add_conf 'include(file="'${RSYSLOG_DYNNAME}'.yaml")'
    cat > "${RSYSLOG_DYNNAME}.yaml" <<'YAMLEOF'
templates:
  - name: json
    type: list
    option.json: "on"
    elements:
      - constant:
          value: '{"short":"'
      - property:
          name: "$!short"
      - constant:
          value: '","other":"'
      - property:
          name: "$!other"
      - constant:
          value: '","mixed":"'
      - property:
          name: "$!mixed"
      - constant:
          value: "\"}\n"
YAMLEOF
else
    add_conf '
template(name="json" type="list" option.json="on") {
        constant(value="{\"short\":\"")
        property(name="$!short")
        constant(value="\",\"other\":\"")
        property(name="$!other")
        constant(value="\",\"mixed\":\"")
        property(name="$!mixed")
        constant(value="\"}\n")
}
'
fi
add_conf '
:msg, contains, "msgnum:" action(type="omfile" template="json"
                                 file=`echo $RSYSLOG_OUT_LOG`)
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown

export EXPECTED='{"short":"a\bb\fc\nd\re\tf","other":"x\u0007y\u001Bz\u001F.","mixed":"q\"\\\n/"}'
cmp_exact

exit_test
