#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A property filter with a regex that does not compile must report the error
# once and then never match; it must not compile the regex again and log the
# error again for every message.
# Oracle: after 50 messages exactly one "Error in regular expression" message
# was written by rsyslogd to its own output file (internal messages go through
# the queue), the invalid filter wrote nothing and a valid filter after it saw
# all 50 messages.
# PROPFILT_INVALID_YAML=1 sets up the invalid filter through the YAML
# frontend (used by yaml-propfilt-regex-invalid-once.sh).
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=50
generate_conf
add_conf '
global(processInternalMessages="on")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
'
if [ "${PROPFILT_INVALID_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
rulesets:
  - name: invalid
    filter: ':msg, ereregex, "msgnum:("'
    actions:
      - type: omfile
        file: "$RSYSLOG_DYNNAME.invalid"
        template: outfmt
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call invalid
'
else
	add_conf '
:msg, ereregex, "msgnum:(" action(type="omfile" file="'$RSYSLOG_DYNNAME'.invalid" template="outfmt")
'
fi
add_conf '
:msg, regex, "msgnum:[0-9]" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
injectmsg 0 $NUMMESSAGES
wait_content "Error in regular expression" "$RSYSLOG2_OUT_LOG"
shutdown_when_empty
wait_shutdown
seq_check
check_file_not_exists "$RSYSLOG_DYNNAME.invalid"
content_count_check "Error in regular expression" 1 "$RSYSLOG2_OUT_LOG"
exit_test
