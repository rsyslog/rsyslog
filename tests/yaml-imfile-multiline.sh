#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# YAML companion for imfile-readmode1.sh, imfile-endregex-oversize.sh and
# imfile-trimlineoverbytes.sh: the multi-line read parameters readMode,
# escapeLF, escapeLF.replacement, endmsg.regex, discardTruncatedMsg,
# msgDiscardingError and trimLineOverBytes set through the YAML frontend.
# Oracle: exact output for the readMode 1 and endmsg.regex inputs once they
# have the expected number of lines; the trimmed record is checked like in
# imfile-trimlineoverbytes.sh (cut prefix present, cut text absent), as the
# LF appended after the cut is a stream layer quirk not tested here.
# The inputs are static files, so there is no race.
. ${srcdir:=.}/diag.sh init
require_plugin imfile
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
X=$(printf 'x%.0s' $(seq 1 200))
printf 'first a\nfirst b\n\nsecond a\n  second b\n\n' > $RSYSLOG_DYNNAME.input.para
printf 'two a\ntwo %s END\nthree a END\n' "$X" > $RSYSLOG_DYNNAME.input.end
printf '0123456789ABcut-away\nlast\n' > $RSYSLOG_DYNNAME.input.trim

cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
global:
  workDirectory: "RSYSLOG_DYNNAME.spool"
  maxMessageSize: 128

modules:
  - load: "../plugins/imfile/.libs/imfile"

templates:
  - name: outfmt
    type: string
    string: "%rawmsg%\n"

inputs:
  - type: imfile
    file: "./RSYSLOG_DYNNAME.input.para"
    tag: "file:"
    readMode: 1
    escapeLF: "on"
    escapeLF.replacement: ""
    ruleset: "para"
  - type: imfile
    file: "./RSYSLOG_DYNNAME.input.end"
    tag: "file:"
    endmsg.regex: "END$"
    discardTruncatedMsg: "on"
    msgDiscardingError: "off"
    ruleset: "end"
  - type: imfile
    file: "./RSYSLOG_DYNNAME.input.trim"
    tag: "file:"
    readMode: 0
    trimLineOverBytes: 12
    ruleset: "trim"

rulesets:
  - name: para
    script: |
      action(type="omfile" file="RSYSLOG_DYNNAME.out.para" template="outfmt")
  - name: end
    script: |
      action(type="omfile" file="RSYSLOG_DYNNAME.out.end" template="outfmt")
  - name: trim
    script: |
      action(type="omfile" file="RSYSLOG_DYNNAME.out.trim" template="outfmt")
YAMLEOF
sed -i -e "s|RSYSLOG_DYNNAME|${RSYSLOG_DYNNAME}|g" "${RSYSLOG_DYNNAME}.yaml"

startup
wait_file_lines $RSYSLOG_DYNNAME.out.para 2
wait_file_lines $RSYSLOG_DYNNAME.out.end 2
wait_content "last" $RSYSLOG_DYNNAME.out.trim
shutdown_when_empty
wait_shutdown

export EXPECTED='first afirst b
second a  second b'
cmp_exact $RSYSLOG_DYNNAME.out.para
export EXPECTED="two a\\ntwo $(printf 'x%.0s' $(seq 1 117))
three a END"
cmp_exact $RSYSLOG_DYNNAME.out.end
content_check "0123456789AB" $RSYSLOG_DYNNAME.out.trim
check_not_present "cut-away" $RSYSLOG_DYNNAME.out.trim
exit_test
