#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2020-04-10 by alorbach, released under ASL 2.0
#
# Exercise imrelp cleanup after abrupt RELP client termination, with the
# receiver running under valgrind (leak check disabled, see TODO below).
# Five tcpflood RELP senders are started one after the other and each is
# killed with SIGKILL in the middle of sending. The 500 ms sleep per round
# only gives the client time to connect and start sending before it is
# killed; it is not part of the oracle.
#
# Oracle: after the last client was killed, netstat is polled until it shows
# no ESTABLISHED TCP session for the receiver's pid and RELP port. A sample
# only counts if netstat succeeded and listed the receiver's listening TCP
# socket. The poll is bounded by TB_TEST_TIMEOUT; a remaining session or no
# usable sample fails the test after shutdown. Errors reported by valgrind
# fail the test through the testbench as usual.
. ${srcdir:=.}/diag.sh init
# netstat is the oracle; skip before the receiver is started
check_command_available netstat
export NUMMESSAGES=1000000 
export USE_VALGRIND="YES"
# TODO remote leak check skip and fix memory leaks caused by session break
export RS_TESTBENCH_LEAK_CHECK=no

mkdir $RSYSLOG_DYNNAME.workdir
generate_conf
hold_listener_port TCPFLOOD_PORT
add_conf '
module(load="../plugins/imrelp/.libs/imrelp")

global(
    workDirectory="'$RSYSLOG_DYNNAME.workdir'"
    maxMessageSize="256k"
)
main_queue(queue.type="Direct")

$LocalHostName test
$AbortOnUncleanConfig on
$PreserveFQDN on

input(	type="imrelp" 
	name="imrelp" 
	port="'$TCPFLOOD_PORT'" 
	ruleset="spool" 
	MaxDataSize="256k"
	KeepAlive="on"
)
template(name="outfmt" type="string" string="%msg:F,58:2%\n")

ruleset(name="spool" queue.type="direct") {
	if $msg contains "msgnum:" then {
		action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
	}
}
'
startup
# How many tcpfloods we run at the same tiem
for ((i=1;i<=5;i++)); do 
        # How many times tcpflood runs in each threads
	./tcpflood -Trelp-plain -p$TCPFLOOD_PORT -m$NUMMESSAGES -s &
	tcpflood_pid=$!

	echo "started tcpflood instance $i (PID $tcpflood_pid)"

	# Give it time to actually connect
	./msleep 500;

	kill -9 $tcpflood_pid # >/dev/null 2>&1;
	wait $tcpflood_pid >/dev/null 2>&1 || true
	echo "killed tcpflood instance $i (PID $tcpflood_pid)"
done;

wait_queueempty

# The receiver notices a killed client asynchronously, so poll until no
# session is left instead of sampling once. A sample only counts if netstat
# succeeded and listed the receiver's own listening TCP socket: a failed or
# incomplete sample must not look like "no sessions". --numeric avoids name
# lookups, which made single calls take up to 30 seconds. A session that
# never goes away, or the lack of a usable sample, fails once
# TB_TEST_TIMEOUT has passed.
rsyslogd_pid=$(cat "$RSYSLOG_PIDBASE.pid")
sessions_closed=0
netstatresult=
deadline=$(( $(date +%s) + TB_TEST_TIMEOUT ))
while :; do
	if sample=$(netstat --all --program --numeric --tcp 2>&1) &&
	   printf '%s\n' "$sample" | grep -v "ESTABLISHED" |
		grep " $rsyslogd_pid/" | grep -q ":$TCPFLOOD_PORT "; then
		netstatresult=$(printf '%s\n' "$sample" | grep "ESTABLISHED" | grep "$rsyslogd_pid" | grep "$TCPFLOOD_PORT")
		if [[ "$netstatresult" == "" ]]; then
			sessions_closed=1
			break
		fi
	else
		netstatresult="no usable netstat sample: $sample"
	fi
	if [ "$(date +%s)" -ge "$deadline" ]; then
		break
	fi
	./msleep 100
done
openfd=$(ls -l "/proc/$(cat $RSYSLOG_PIDBASE$1.pid)/fd" | wc -l)

shutdown_when_empty
wait_shutdown

if [ "$sessions_closed" -eq 1 ]
then
	echo "OK!"
else
	echo "STILL OPENED Connections: "
	echo $netstatresult
	echo "Open files at the end: "
	echo $openfd
	error_exit 1 
fi

exit_test
