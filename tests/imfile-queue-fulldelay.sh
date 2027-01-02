#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A single imfile batch crosses fullDelayMark on an initially empty ruleset
# queue. The 98th enqueue needs a worker to drain the first 97 records.
# Require all 100 IDs before sending TERM, which itself releases full delay
# and could hide the stall. Check again after shutdown for late duplicates.
. "${srcdir:=.}/diag.sh" init
export NUMMESSAGES=100
generate_conf
if [ "${1:-}" = yaml ]; then
	require_yaml_support
	add_conf 'include(file="'"${TESTCONF_NM}.yaml"'")
'
	add_yaml_conf 'modules:
  - load: "../plugins/imfile/.libs/imfile"
    stateFile.directory: "'"$RSYSLOG_DYNNAME.spool"'"
templates:
  - name: outfmt
    type: string
    string: "%msg:F,58:2%\n"
rulesets:
  - name: batch
    queue.type: FixedArray
    queue.size: 100
    queue.workerThreads: 1
    queue.fullDelayMark: 97
    queue.lightDelayMark: 85
    script: |
      action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
inputs:
  - type: imfile
    file: "./'"$RSYSLOG_DYNNAME.input"'"
    tag: "file:"
    ruleset: batch
    maxSubmitAtOnce: 100'
else
	add_conf '
module(load="../plugins/imfile/.libs/imfile" stateFile.directory="'"$RSYSLOG_DYNNAME.spool"'")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="batch" queue.type="FixedArray" queue.size="100" queue.workerThreads="1"
        queue.fullDelayMark="97" queue.lightDelayMark="85") {
    action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
}
input(type="imfile" file="./'"$RSYSLOG_DYNNAME.input"'" tag="file:" ruleset="batch" maxSubmitAtOnce="100")
'
fi

# Prewrite the entire file so imfile cannot flush a shorter batch at EOF.
./inputfilegen -m "$NUMMESSAGES" > "$RSYSLOG_DYNNAME.input" || error_exit 1
rsyslogd_config_check || error_exit 1
startup
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
seq_check
shutdown_when_empty
wait_shutdown
seq_check
exit_test
