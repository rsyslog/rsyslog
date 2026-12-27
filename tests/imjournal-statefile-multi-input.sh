#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# With input()
# instances, imjournal turns the configured StateFile path into a directory
# that holds one state file per input. It used to remove() whatever was at
# that path when it was not a directory, ignoring errors.
# Phase 1: the path is a FIFO. It must survive startup and shutdown, and the
#          "neither a directory nor a regular file" error must be logged.
# Phase 2: the path is a regular file (the state file of an earlier
#          configuration without input() instances). It must be replaced by
#          a directory, as before.
# No journal message is needed: the path is handled in activateCnf. Oracle:
# file type of the path after shutdown, plus the error text in phase 1.
# Before the fix, phase 1 found a directory with the state files "default"
# and "r1" in place of the FIFO.
# IMJOURNAL_MULTI_YAML=1 loads imjournal and its input through the YAML
# frontend (used by yaml-imjournal-statefile-multi-input.sh).
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh require-journalctl
require_plugin imjournal
STATEPATH="$(pwd)/$RSYSLOG_DYNNAME.state"

write_conf() {
	generate_conf "$1"
	if [ "${IMJOURNAL_MULTI_YAML:-0}" = "1" ]; then
		cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imjournal/.libs/imjournal"
    StateFile: "$STATEPATH"
rulesets:
  - name: r1
    actions:
      - type: omfile
        file: "$RSYSLOG_DYNNAME.r1.log"
inputs:
  - type: imjournal
    ruleset: r1
YAMLEOF
		add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
' "$1"
	else
		add_conf '
module(load="../plugins/imjournal/.libs/imjournal" StateFile="'$STATEPATH'")
ruleset(name="r1") { action(type="omfile" file="'$RSYSLOG_DYNNAME.r1.log'") }
input(type="imjournal" ruleset="r1")
' "$1"
	fi
	add_conf '
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
' "$1"
}

# phase 1: FIFO
mkfifo "$STATEPATH" || error_exit 1
write_conf ""
startup
shutdown_when_empty
wait_shutdown
if [ ! -p "$STATEPATH" ]; then
	echo "FAIL: the FIFO at the state path was replaced:"
	ls -la "$STATEPATH"
	error_exit 1
fi
content_check "is neither a directory nor a regular file" "$RSYSLOG_OUT_LOG"
rm -f "$STATEPATH"

# phase 2: regular file from an older configuration
echo "old state" > "$STATEPATH"
write_conf 2
startup 2
shutdown_when_empty 2
wait_shutdown 2
if [ ! -d "$STATEPATH" ]; then
	echo "FAIL: the old state file was not replaced by a directory:"
	ls -la "$STATEPATH"
	error_exit 1
fi
rm -rf "$STATEPATH"
exit_test
