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
# because absolute times depend on the build, the platform and the load of
# the host. With a search per member, one copy costs more than parsing and
# the extra copies took seven times the baseline or more (gcc -O2);
# without it they took about half of it at most (ASan). A factor of
# three leaves room for load that hits only one of the two runs; it is not
# a performance target.
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUMKEYS=10000
python3 -c "
import sys
n = int(sys.argv[1])
sys.stdout.write('@cee:{' + ','.join('\"k%d\":%d' % (i, i) for i in range(n)) + '}\n')
" "$NUMKEYS" > "$RSYSLOG_DYNNAME.json"

# date has no portable sub-second format
now_ms() {
	python3 -c 'import time; print(int(time.time() * 1000))'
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

# The quadratic behavior is deterministic, load on the host is not: a
# regression exceeds the limit in every measurement, a busy runner only in
# some. So measure up to three times and fail only if all of them exceed it.
for attempt in 1 2 3; do
	run_once 'set $.c20 = $!;'
	baseline=$elapsed
	cmp_exact

	run_once "$copies"
	cmp_exact
	extra=$(( elapsed - baseline ))
	echo "attempt $attempt: one copy: $baseline ms, twenty copies: $elapsed ms"
	if [ "$extra" -lt $(( baseline * 3 )) ]; then
		exit_test
	fi
	echo "attempt $attempt: 19 more copies of \$! with $NUMKEYS members took $extra ms, baseline $baseline ms (limit: 3 times)"
done
echo "FAIL: the limit was exceeded in all three measurements"
error_exit 1
