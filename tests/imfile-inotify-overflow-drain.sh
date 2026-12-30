#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: after an inotify queue overflow imfile must read the files
# it already follows, not only rescan for new names (ANT-2026-5L7B4WYF).
#
# Setup: one input follows $DYN.svc/*.log, a second one $DYN.tenant/*.log.
# A helper renames a file in the tenant directory in a tight loop. Each
# rename queues two events, so the inotify queue (fs.inotify.max_queued_events)
# overflows and further events, including IN_MODIFY of the svc files, are lost.
# While the flood runs, one line is appended to each of 16 files svc/sN.log,
# 0.1 s apart. Separate files matter: a later surviving IN_MODIFY of the same
# file would read all earlier lines and hide the loss.
#
# The flood keeps running after the last write until imfile has logged one
# more "inotify queue overflow" warning, so at least one overflow (and its
# recovery) happens after all 16 lines were written; otherwise the oracle
# could pass vacuously. The flood helper stops itself after 120 s.
#
# Oracle: once the flood is stopped and a probe line in a separate file has
# arrived (imfile has handled every queued event, overflow included), all
# 16 lines must be in the output. Before the fix the overflow handler only
# rescanned names; lines whose IN_MODIFY was dropped stayed unread until the
# next write to that file. The test is skipped when no overflow occurs within
# 60 s (for example with a very large max_queued_events), when no further
# overflow follows the writes within 30 s (inconclusive), or without Python.
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify-only
export IMFILE_MODE=inotify
if [ -z "$PYTHON" ] || ! command -v "$PYTHON" > /dev/null; then
	echo "SKIP: no Python interpreter for the flood helper"
	skip_test
fi
mkdir "$RSYSLOG_DYNNAME.svc" "$RSYSLOG_DYNNAME.tenant" "$RSYSLOG_DYNNAME.spool"
for n in $(seq 1 16); do
	echo "started-$n" > "$RSYSLOG_DYNNAME.svc/s$n.log"
done
echo started-probe > "$RSYSLOG_DYNNAME.svc/probe.log"
generate_conf
add_conf '
global(workDirectory="'$RSYSLOG_DYNNAME'.spool" processInternalMessages="on")
module(load="../plugins/imfile/.libs/imfile" mode="inotify")
template(name="plain" type="string" string="%msg%\n")
input(type="imfile" file="'$PWD/$RSYSLOG_DYNNAME'.svc/*.log" tag="svc:")
input(type="imfile" file="'$PWD/$RSYSLOG_DYNNAME'.tenant/*.log" tag="tenant:")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="plain")
'
startup
wait_content "started-16"
$PYTHON - "$RSYSLOG_DYNNAME.tenant" <<'PY' &
import os, sys, time
d = sys.argv[1]
open(d + "/x", "w").close()
deadline = time.time() + 120
while time.time() < deadline:
    for _ in range(1000):
        os.rename(d + "/x", d + "/y")
        os.rename(d + "/y", d + "/x")
PY
flood=$!
trap 'kill $flood 2>/dev/null' EXIT
overflow=0
for i in $(seq 1 600); do
	if grep -q "inotify queue overflow" "$RSYSLOG_OUT_LOG"; then
		overflow=1
		break
	fi
	$TESTTOOL_DIR/msleep 100
done
if [ $overflow -eq 0 ]; then
	kill $flood; wait $flood 2>/dev/null
	shutdown_immediate
	wait_shutdown
	echo "SKIP: inotify queue did not overflow within 60 s"
	skip_test
fi
for n in $(seq 1 16); do
	echo "during-$n" >> "$RSYSLOG_DYNNAME.svc/s$n.log"
	$TESTTOOL_DIR/msleep 100
done
# keep flooding until imfile has handled one more overflow after the writes
overflows=$(grep -c "inotify queue overflow" "$RSYSLOG_OUT_LOG")
later=0
for i in $(seq 1 300); do
	if [ "$(grep -c "inotify queue overflow" "$RSYSLOG_OUT_LOG")" -gt "$overflows" ]; then
		later=1
		break
	fi
	$TESTTOOL_DIR/msleep 100
done
kill $flood
wait $flood 2>/dev/null
if [ $later -eq 0 ]; then
	echo "SKIP: no inotify overflow after the writes within 30 s (inconclusive)"
	shutdown_immediate
	wait_shutdown
	skip_test
fi
# imfile has caught up once a probe line arrives; repeat the write because
# its own event may be dropped while the queue is still full
caught_up=0
for i in $(seq 1 120); do
	echo "probe-$i" >> "$RSYSLOG_DYNNAME.svc/probe.log"
	$TESTTOOL_DIR/msleep 500
	if grep -q "^probe-" "$RSYSLOG_OUT_LOG"; then
		caught_up=1
		break
	fi
done
[ $caught_up -eq 1 ] || { echo "FAIL: imfile did not catch up after the flood"; error_exit 1; }
missing=
for n in $(seq 1 16); do
	grep -q "^during-$n\$" "$RSYSLOG_OUT_LOG" || missing="$missing during-$n"
done
shutdown_when_empty
wait_shutdown
if [ -n "$missing" ]; then
	echo "FAIL: lines written during the overflow were not read:$missing"
	error_exit 1
fi
exit_test
