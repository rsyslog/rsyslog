#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that imtcp keeps receiving while impstats waits on a full queue with a
# sender statistics line (global senders.keepTrack="on").
# The stats ruleset writes only the "_sender_stat" lines, through a two-slot
# action queue with a 120 second enqueue timeout, to a FIFO that has no reader
# yet. So once the first sender is known, impstats blocks in that enqueue
# within a few of its 1-second rounds. The test sends one message per second,
# each on a new connection, for ten seconds.
# PASS: all messages are in the output file within 20 seconds after that.
# FAIL: wait_file_lines times out, because the imtcp workers wait in
# statsRecordSender() for the sender table lock that impstats holds.
# Finally a reader opens the FIFO, so that the queue drains and impstats is no
# longer blocked at shutdown.
# IMTCP_SENDERS_YAML=1 sets senders.keepTrack and loads impstats through the
# YAML frontend (used by yaml-imtcp-impstats-senders-queue-full.sh).
. ${srcdir:=.}/diag.sh init
require_plugin impstats
export NUMMESSAGES=10
SENDERSTATS_FIFO="$RSYSLOG_DYNNAME.senderstats.fifo"
mkfifo "$SENDERSTATS_FIFO"
generate_conf
if [ "${IMTCP_SENDERS_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
global:
  senders.keepTrack: "on"
modules:
  - load: "../plugins/impstats/.libs/impstats"
    interval: "1"
    ruleset: stats
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
global(senders.keepTrack="on")
module(load="../plugins/impstats/.libs/impstats" interval="1" ruleset="stats")
'
fi
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0"
	listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if ($msg contains "msgnum:") then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")

ruleset(name="stats" queue.type="Direct") {
	if ($msg contains "_sender_stat") then
		action(type="omfile" file="'$SENDERSTATS_FIFO'"
			queue.type="LinkedList" queue.size="2" queue.dequeueBatchSize="1"
			queue.timeoutEnqueue="120000")
}
'
startup
for i in $(seq 0 $((NUMMESSAGES - 1))); do
	tcpflood -m1 -i"$i"
	$TESTTOOL_DIR/msleep 1000
done
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES" 20

cat "$SENDERSTATS_FIFO" > "$RSYSLOG_DYNNAME.senderstats.log" &
wait_content "_sender_stat" "$RSYSLOG_DYNNAME.senderstats.log"
shutdown_when_empty
wait_shutdown
seq_check
exit_test
