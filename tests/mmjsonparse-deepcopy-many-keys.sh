#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: copying a JSON object with many members (set $.cN = $!, which
# goes through jsonDeepCopy()) must not take time that grows with the
# square of the member count.
# jsonDeepCopy() used to look every key up in the partially built copy
# before adding it, so one copy of an object with n members cost O(n^2)
# key compares, paid again on every copy of every message.
# Setup: imfile reads one line holding a cee JSON object with 10000
# distinct members (about 130 kB; maxMessageSize raised to fit) and
# mmjsonparse turns it into $!. Two runs use the same input: the baseline
# run copies $! once, the copy run copies it into twenty distinct local
# variables (distinct names, so no merge into an existing object).
# Parsing itself is not linear (libfastjson's tokener and the merge into
# $! look keys up too), so the baseline run is not short.
# Oracle: (1) the copy run's last copy holds every member (first and last
# key via template properties), and (2) the 19 extra copies take less than
# three times the baseline run. The limit is relative to the baseline
# because absolute times depend on the build and the platform. With a
# search per member, one copy costs more than parsing and the extra copies
# took seven times the baseline or more (gcc -O2); without it they took
# about half of it at most (ASan). The factor of three is not a
# performance target.
# Measurement: both runs are measured three times, alternating, on the
# monotonic clock, and the comparison uses the shortest baseline run and
# the shortest copy run. Load on the host can only make a run longer, so
# the shortest of several runs is the one least disturbed. A single slow
# baseline run therefore cannot raise the limit and hide a regression, and
# a single slow copy run cannot fail the test. All three rounds always run;
# the test does not stop at the first round that looks good.
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUMKEYS=10000
python3 -c "
import sys
n = int(sys.argv[1])
sys.stdout.write('@cee:{' + ','.join('\"k%d\":%d' % (i, i) for i in range(n)) + '}\n')
" "$NUMKEYS" > "$RSYSLOG_DYNNAME.json"

# date has no portable sub-second format. The monotonic clock is system
# wide, so values from separate python3 processes can be subtracted.
now_ms() {
	python3 -c 'import time; print(int(time.monotonic() * 1000))'
}

# $1: RainerScript statements to run between parse and output
run_once() {
	generate_conf
	add_conf '
global(maxMessageSize="1m")
module(load="../plugins/imfile/.libs/imfile")
module(load="../plugins/mmjsonparse/.libs/mmjsonparse")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" tag="file:")
template(name="outfmt" type="string"
	 string="%$.c20!k0% %$.c20!k'$((NUMKEYS - 1))'% %parsesuccess%\n")
if $msg contains "@cee:" then {
	action(type="mmjsonparse")
	'"$1"'
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
	rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.input"
	cp "$RSYSLOG_DYNNAME.json" "$RSYSLOG_DYNNAME.input"
	local start
	start=$(now_ms)
	startup
	wait_file_lines "$RSYSLOG_OUT_LOG" 1 400
	elapsed=$(( $(now_ms) - start ))
	shutdown_when_empty
	wait_shutdown
}

export EXPECTED="0 $((NUMKEYS - 1)) OK"
copies=
for i in $(seq 1 20); do copies="$copies set \$.c$i = \$!;"; done

# See "Measurement" in the header for why the shortest run of each kind is
# compared and why there is no early exit.
best_baseline=
best_copy=
for round in 1 2 3; do
	run_once 'set $.c20 = $!;'
	cmp_exact
	baseline=$elapsed

	run_once "$copies"
	cmp_exact
	echo "round $round: one copy: $baseline ms, twenty copies: $elapsed ms"
	if [ -z "$best_baseline" ] || [ "$baseline" -lt "$best_baseline" ]; then
		best_baseline=$baseline
	fi
	if [ -z "$best_copy" ] || [ "$elapsed" -lt "$best_copy" ]; then
		best_copy=$elapsed
	fi
done
extra=$(( best_copy - best_baseline ))
echo "shortest runs: one copy: $best_baseline ms, twenty copies: $best_copy ms"
if [ "$extra" -ge $(( best_baseline * 3 )) ]; then
	echo "FAIL: 19 more copies of \$! with $NUMKEYS members took $extra ms, baseline $best_baseline ms (limit: 3 times)"
	error_exit 1
fi
exit_test
