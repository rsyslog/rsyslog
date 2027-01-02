#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A reserved metadata name must be skipped, in any spelling: on a
# case-insensitive file system .ENCINFO is the same file. An ordinary
# encrypted destination must produce both data and metadata before orderly
# shutdown completes.
# yaml-omfile-encrypted-names.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
generate_conf
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
templates:
  - name: dest
    type: string
    string: "./$RSYSLOG_DYNNAME.%msg:F,58:2%"

rulesets:
  - name: rs
    actions:
      - type: omfile
        dynafile: dest
        cry.provider: gcry
        cry.key: "1234567890123456"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
template(name="dest" type="string" string="./'$RSYSLOG_DYNNAME'.%msg:F,58:2%")
ruleset(name="rs") {
    action(type="omfile" dynafile="dest" cry.provider="gcry" cry.key="1234567890123456")
}
'
fi
add_conf '
if $msg startswith " record:" then
    call rs
'
startup
injectmsg_literal "<167>Mar  1 01:00:00 host tag: record:reserved.encinfo"
injectmsg_literal "<167>Mar  1 01:00:00 host tag: record:upper.ENCINFO"
injectmsg_literal "<167>Mar  1 01:00:00 host tag: record:normal"
shutdown_when_empty
wait_shutdown
test ! -e "$RSYSLOG_DYNNAME.reserved.encinfo" || error_exit 1
test ! -e "$RSYSLOG_DYNNAME.upper.ENCINFO" || error_exit 1
test -s "$RSYSLOG_DYNNAME.normal" || error_exit 1
test -s "$RSYSLOG_DYNNAME.normal.encinfo" || error_exit 1
exit_test
