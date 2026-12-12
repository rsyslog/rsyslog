#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify the regex lookup key-length limit (lookup_table parameter
# regex.maxKeyLength). A key exactly at the limit must still be matched, a
# longer key must return the table's nomatch value without evaluating any
# pattern, and maxKeyLength="0" must disable the limit. The oracle is the
# exact output line "hit miss hit" for the three lookups.
# LOOKUP_REGEX_LIMIT_YAML=1 defines the tables through the YAML frontend
# (used by yaml-lookup-regex-limit.sh) to prove both frontends pass the
# parameter to the shared lookup_table backend.
. "${srcdir:=.}/diag.sh" init
generate_conf
echo '{"version":1,"type":"regex","nomatch":"miss","table":[{"regex":"^ab","tag":"hit"}]}' > "$RSYSLOG_DYNNAME.tbl"
if [ "${LOOKUP_REGEX_LIMIT_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
lookup_tables:
  - name: short
    file: "$RSYSLOG_DYNNAME.tbl"
    regex.maxKeyLength: 2
  - name: unlimited
    file: "$RSYSLOG_DYNNAME.tbl"
    regex.maxKeyLength: 0
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
lookup_table(name="short" file="'$RSYSLOG_DYNNAME'.tbl" regex.maxKeyLength="2")
lookup_table(name="unlimited" file="'$RSYSLOG_DYNNAME'.tbl" regex.maxKeyLength="0")
'
fi
add_conf '
template(name="out" type="string" string="%$.a% %$.b% %$.c%\n")
if $msg contains "msgnum:" then {
 set $.a = lookup("short","ab");
 set $.b = lookup("short","abc");
 set $.c = lookup("unlimited","abc");
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
export EXPECTED='hit miss hit'
cmp_exact "$RSYSLOG_OUT_LOG"
exit_test
