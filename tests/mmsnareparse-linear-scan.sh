#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The cost of mmsnareparse per message must grow linearly with the length of
# the event description. Two scans used to be quadratic:
# - The key scan in parse_key_value_sequence() restarted at every character
#   of an uppercase word that is not followed by ':', so "AAAA..." cost O(n^2).
# - looks_like_label_start() looked ahead to the end of the text at every
#   single space, so "A A A ..." cost O(n^2).
# Stimulus (imtcp, maxMessageSize 256k): first 4 control events whose
# ~200 kB description after "Subject:" is lowercase ("aaaa..." and
# "a a a ..."), which no label/key scan looks at twice, then 4 test events
# of the same size with the uppercase patterns above (2 of each).
# Oracle: the test batch must be done within 10x the control batch time
# plus 10 s, and all 8 events are parsed (event ID 4634 written). The ratio
# makes the oracle independent of machine speed and sanitizers: a fixed
# build needs about as long for both batches; an unfixed build needs about
# 10 s per test event even at -O2 without sanitizers (the cost grows with the
# square of the size).
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
check_command_available python3
export NUMMESSAGES=8
generate_conf
add_conf '
global(maxMessageSize="256k")
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmsnareparse/.libs/mmsnareparse")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="testing")
template(name="outfmt" type="string" string="%$!win!Event!EventID%\n")
ruleset(name="testing") {
    action(type="mmsnareparse")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
python3 - "$RSYSLOG_DYNNAME" <<'PY'
import sys
N = 200000
fields = ["MSWinEventLog", "1", "Security", "10105", "Thu Jan 01 00:00:00 2026", "4634",
          "Microsoft-Windows-Security-Auditing", "N/A", "N/A", "Success Audit", "winhost", "Logon", ""]

def write(name, runs):
    with open(sys.argv[1] + "." + name, "w") as f:
        for run in runs:
            description = "An account was logged off.   Subject:  " + run
            f.write("<13>1 2026-01-01T00:00:00Z winhost - - - - " + "\t".join(fields + [description]) + "\n")

write("control", ["a" * N, "a " * (N // 2)] * 2)
write("test", ["A" * N, "A " * (N // 2)] * 2)
PY
now_ms() { echo $(( $(date +%s%N) / 1000000 )); }
start=$(now_ms)
tcpflood -I "$RSYSLOG_DYNNAME.control"
wait_file_lines "$RSYSLOG_OUT_LOG" 4
control_ms=$(( $(now_ms) - start ))
limit_s=$(( (control_ms * 10) / 1000 + 10 ))
start=$(now_ms)
tcpflood -I "$RSYSLOG_DYNNAME.test"
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES $limit_s
echo "mmsnareparse: control batch ${control_ms} ms, test batch $(( $(now_ms) - start )) ms (limit ${limit_s} s)"
shutdown_when_empty
wait_shutdown
if [ "$(command grep -c '^4634$' "$RSYSLOG_OUT_LOG")" -ne $NUMMESSAGES ]; then
    echo "FAIL: not every event was parsed"; cat "$RSYSLOG_OUT_LOG"; error_exit 1
fi
exit_test
