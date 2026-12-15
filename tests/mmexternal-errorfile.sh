#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify mmexternal's errorFile parameter: when the helper cannot process a
# message, the message must continue unmodified to the next action and one
# JSON Lines record with binary, reason and rawmsg must be written to
# errorFile. Two helpers cover two skip paths: one exits after reading the
# request without a reply, the other answers with a line that is not JSON.
# Oracle: all four messages reach the omfile output, and each error file
# holds exactly two records naming its skip reason and the raw messages.
# MMEXTERNAL_ERRORFILE_YAML=1 configures the actions through the YAML
# frontend (used by yaml-mmexternal-errorfile.sh).
. ${srcdir:=.}/diag.sh init
helper="${srcdir}/testsuites/mmexternal-exit-after-read.sh"
badhelper="${srcdir}/testsuites/mmexternal-invalid-reply.sh"
ERRFILE2="$RSYSLOG_DYNNAME.errfile2"
generate_conf
if [ "${MMEXTERNAL_ERRORFILE_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/mmexternal/.libs/mmexternal"
templates:
  - name: outfmt
    type: string
    string: "%msg%\\n"
rulesets:
  - name: skiptest
    script: |
      action(type="mmexternal" binary="$helper" errorFile="$RSYSLOG2_OUT_LOG")
      action(type="omfile" template="outfmt" file="$RSYSLOG_OUT_LOG")
  - name: badreply
    script: |
      action(type="mmexternal" binary="$badhelper" errorFile="$ERRFILE2")
      action(type="omfile" template="outfmt" file="$RSYSLOG_OUT_LOG")
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "skip-me" then call skiptest
if $msg contains "bad-reply" then call badreply
'
else
	add_conf '
module(load="../plugins/mmexternal/.libs/mmexternal")
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "skip-me" then {
	action(type="mmexternal" binary="'$helper'" errorFile="'$RSYSLOG2_OUT_LOG'")
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
if $msg contains "bad-reply" then {
	action(type="mmexternal" binary="'$badhelper'" errorFile="'$ERRFILE2'")
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
'
fi
startup
injectmsg literal "<13>Mar 10 01:00:00 host tag:skip-me-1"
injectmsg literal "<13>Mar 10 01:00:00 host tag:skip-me-2"
injectmsg literal "<13>Mar 10 01:00:00 host tag:bad-reply-1"
injectmsg literal "<13>Mar 10 01:00:00 host tag:bad-reply-2"
wait_file_lines "$RSYSLOG_OUT_LOG" 4
shutdown_when_empty
wait_shutdown

content_check "skip-me-1" "$RSYSLOG_OUT_LOG"
content_check "skip-me-2" "$RSYSLOG_OUT_LOG"
content_count_check '"reason":"program terminated while responding"' 2 "$RSYSLOG2_OUT_LOG"
content_check '"rawmsg":"<13>Mar 10 01:00:00 host tag:skip-me-1"' "$RSYSLOG2_OUT_LOG"
content_check '"rawmsg":"<13>Mar 10 01:00:00 host tag:skip-me-2"' "$RSYSLOG2_OUT_LOG"
content_check '"binary":"' "$RSYSLOG2_OUT_LOG"
content_check "bad-reply-1" "$RSYSLOG_OUT_LOG"
content_check "bad-reply-2" "$RSYSLOG_OUT_LOG"
content_count_check '"reason":"invalid reply"' 2 "$ERRFILE2"
content_check '"rawmsg":"<13>Mar 10 01:00:00 host tag:bad-reply-1"' "$ERRFILE2"
content_check '"rawmsg":"<13>Mar 10 01:00:00 host tag:bad-reply-2"' "$ERRFILE2"
exit_test
