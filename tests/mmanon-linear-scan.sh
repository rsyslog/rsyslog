#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The cost of mmanon per message must grow linearly with its length. Its check
# for a decimal octet scanned a whole run of digits again at every position, so
# the cost of a message with one long run grew with the square of its length.
# Stimulus: with maxMessageSize=256k over imtcp, first 4 control messages of
# 200 kB without digits, then 4 messages of the same size with one run of digits.
# Oracle: the second batch must be processed within 10x the time of the first
# one plus 10 s. The ratio makes the oracle independent of the speed of the
# machine and of sanitizers: with the fix both batches need about the same time
# (a second), without it the second one needs minutes. The digits must stay
# unchanged.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
export NUMMESSAGES=8
generate_conf
add_conf '
global(maxMessageSize="256k")
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmanon/.libs/mmanon")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="testing")
template(name="outfmt" type="string" string="%msg:1:12%\n")
ruleset(name="testing") {
    action(type="mmanon")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
python3 - "$RSYSLOG_DYNNAME.control" "$RSYSLOG_DYNNAME.digits" <<'PY'
import sys
N = 200000
with open(sys.argv[1], "w") as f:
    for _ in range(4):
        f.write("<13>Jan  1 00:00:00 host tag: " + "g" * N + "\n")
with open(sys.argv[2], "w") as f:
    for _ in range(4):
        f.write("<13>Jan  1 00:00:00 host tag: " + "1" * N + "\n")
PY
now_ms() { echo $(( $(date +%s%N) / 1000000 )); }
start=$(now_ms)
tcpflood -I "$RSYSLOG_DYNNAME.control"
wait_file_lines "$RSYSLOG_OUT_LOG" 4
control_ms=$(( $(now_ms) - start ))
limit_s=$(( (control_ms * 10) / 1000 + 10 ))
start=$(now_ms)
tcpflood -I "$RSYSLOG_DYNNAME.digits"
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES $limit_s
digits_ms=$(( $(now_ms) - start ))
echo "mmanon: control batch ${control_ms} ms, digits batch ${digits_ms} ms (limit ${limit_s} s)"
shutdown_when_empty
wait_shutdown
if [ "$(command grep -c '^ 11111111111$' "$RSYSLOG_OUT_LOG")" -ne 4 ]; then
    echo "FAIL: digit runs were changed"; cat "$RSYSLOG_OUT_LOG"; error_exit 1
fi
exit_test
