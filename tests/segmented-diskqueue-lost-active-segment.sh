#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A segmentedDisk queue must report the loss of its active segment even if
# no checkpoint has recorded a record of that segment yet.
#
# Background: after a crash, recovery fills a reserved segment ID whose file
# was never created with an empty segment, so that the reader does not report
# a loss where none happened. It must not do that for a segment whose file
# existed. The store tells the two apart by a state write it makes as soon as
# the file is there.
#
# Setup: a ruleset queue of type segmentedDisk takes 1200 messages while its
# action is held, so no checkpoint follows the records, and rsyslogd is
# killed. The test requires that the active segment holds records and that
# the state does not name it as a data segment, then removes its file. The
# queue is a ruleset queue so that rsyslogd's own messages, which go through
# the main queue, reach a configured diagnostics file.
#
# Stimulus: rsyslogd is started again and gets 100 new messages. A missing
# segment is only noticed when the reader has to walk across its ID, and that
# takes a newer segment behind it.
#
# Oracle:
# - the diagnostics file names the removed segment as missing;
# - every message stored before the removed segment and every new message is
#   delivered exactly once, and none of the removed segment.
#
# All waits poll for the awaited state and are bounded by TB_TEST_TIMEOUT.
. ${srcdir:=.}/diag.sh init
check_command_available python3
require_plugin omtesting
export NUMMESSAGES=1200
NEW_MESSAGES=100
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"
QUEUE_DIR="$SPOOL_DIR/heldq.segq"
DIAG_LOG="$PWD/${RSYSLOG_DYNNAME}.diag.log"

write_conf() {
	generate_conf
	add_conf '
module(load="../plugins/omtesting/.libs/omtesting")
global(workDirectory="'$SPOOL_DIR'")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="held" queue.type="segmentedDisk" queue.filename="heldq"
	queue.maxFileSize="8k" queue.dequeueBatchSize="32"
	queue.saveOnShutdown="on") {
	'"$1"'
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
if ($msg contains "msgnum:") then {
	call held
} else if ($syslogtag startswith "rsyslogd") then {
	action(type="omfile" file="'$DIAG_LOG'")
}
'
}

write_conf ':omtesting:sleep 10 0'
startup
wait_rsyslog_instance_pid
injectmsg
# imdiag's queue-empty check also counts the held ruleset queue, so it cannot
# tell when the main queue has passed everything on. The store itself can.
fill_deadline=$(( SECONDS + TB_TEST_TIMEOUT ))
until [ "$(python3 "$srcdir/segdisk-inspect.py" "$QUEUE_DIR" 2>/dev/null |
	python3 -c 'import json, sys; print(json.load(sys.stdin)["record_count"])' 2>/dev/null)" = "$NUMMESSAGES" ]; do
	if (( SECONDS >= fill_deadline )); then
		echo "FAIL: the queue did not take all $NUMMESSAGES messages within $TB_TEST_TIMEOUT seconds"
		kill -9 "$(cat "$RSYSLOG_PIDBASE.pid")" 2>/dev/null
		error_exit 1
	fi
	$TESTTOOL_DIR/msleep 100
done
. "$srcdir/diag.sh" kill-immediate
wait_shutdown
# The held action may have written the record it was working on. Only the
# second run is judged.
rm -f "$RSYSLOG_OUT_LOG" "$DIAG_LOG"

python3 "$srcdir/segdisk-inspect.py" "$QUEUE_DIR" >"${RSYSLOG_DYNNAME}.before.json"
if ! read -r lost_id first_lost lost_path < <(python3 -c '
import json, sys
d = json.load(open(sys.argv[1]))
newest = max((s for s in d["state_slots"] if s["valid"]), key=lambda s: s["generation"])
unsealed = [s for s in d["segments"] if not s["sealed"]]
assert len(unsealed) == 1, "expected exactly one unsealed segment"
lost = unsealed[0]
assert lost["id"] == newest["active_segment"], "unsealed segment is not the active one"
assert lost["records"], "the active segment holds no record"
assert newest["last_data_segment"] < lost["id"], "a checkpoint already covers the active segment"
assert any(s["sealed"] for s in d["segments"]), "no older segment"
print(lost["id"], lost["records"][0]["message_number"], lost["path"])' "${RSYSLOG_DYNNAME}.before.json"); then
	echo "FAIL: setup: the store is not in the state this test needs"
	error_exit 1
fi
rm -f "$lost_path"
echo "removed active segment $lost_id ($lost_path), first message in it: $first_lost"

write_conf '# no delay in the second run'
startup
wait_rsyslog_instance_pid
injectmsg "$NUMMESSAGES" "$NEW_MESSAGES"
wait_content "$(printf '%08d' $((NUMMESSAGES + NEW_MESSAGES - 1)))"
wait_content "expected segment $lost_id is missing during lazy dequeue" "$DIAG_LOG"
shutdown_when_empty
wait_shutdown

if ! awk -v first="$first_lost" -v old="$NUMMESSAGES" -v all="$((NUMMESSAGES + NEW_MESSAGES))" '
	{ seen[$1 + 0]++ }
	END {
		for (i = 0; i < all; i++) {
			want = (i < first || i >= old) ? 1 : 0
			if (seen[i] + 0 != want) {
				printf "message %d delivered %d times, expected %d\n", i, seen[i] + 0, want
				bad = 1
			}
		}
		exit bad
	}' "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: the delivered messages do not match"
	error_exit 1
fi
rm -rf "$SPOOL_DIR"
exit_test
