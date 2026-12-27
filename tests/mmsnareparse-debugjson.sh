#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A parsed event with no leftover text still has an empty Unparsed
# array in debug mode. Match the event ID as well to rule out parse failure.
# MMSNAREPARSE_DEBUGJSON_YAML=1 configures the action through the YAML
# frontend (used by yaml-mmsnareparse-debugjson.sh).
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
template(name="outfmt" type="string" string="%$!win!Event!EventID%,%$!win!Unparsed%\n")
'
if [ "${MMSNAREPARSE_DEBUGJSON_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/mmsnareparse/.libs/mmsnareparse"
rulesets:
  - name: parse
    actions:
      - type: mmsnareparse
        emit.debugjson: "on"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
call parse
'
else
	add_conf '
module(load="../plugins/mmsnareparse/.libs/mmsnareparse")
action(type="mmsnareparse" emit.debugjson="on")
'
fi
add_conf '
action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
cat <<'MSG' > "$RSYSLOG_DYNNAME.input"
<13>1 2025-02-18T06:42:17.554128Z DC25 - - - - MSWinEventLog	1	Security	802301	Tue Feb 18 06:42:17 2025	4624	Microsoft-Windows-Security-Auditing	N/A	N/A	Success Audit	DC25	Logon		An account was successfully logged on.    Logon Information:   Logon Type:  2	-802301
MSG
injectmsg_file "$RSYSLOG_DYNNAME.input"
shutdown_when_empty
wait_shutdown
content_check --regex '^4624,\[ *\]$' "$RSYSLOG_OUT_LOG"
exit_test
