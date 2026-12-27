#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released  under ASL 2.0
# Written 2019-06-12 by Rainer Gerhards
export TEST_MAX_RUNTIME=7200
# Exercise multi-file async gzip writing across repeated HUPs. The tcpflood pid
# and marker prove the background sender completed normally before shutdown and
# cross-file sequence validation.
# A HUP must take the action lock that all ten workers use, and each worker
# keeps it for a whole batch. Almost every message here evicts a file from the
# dynafile cache, so a default batch of 1024 holds the lock very long on a slow
# machine. Small batches keep the HUP wait well below the limit of issue_HUP.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=100000
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
main_queue(queue.workerThreads="10" queue.workerThreadMinimumMessages="200"
	   queue.dequeueBatchSize="32")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string"
	 string="%msg:F,58:2%,%msg:F,58:3%,%msg:F,58:4%\n")
template(name="dynfile" type="string" string="'$RSYSLOG_OUT_LOG'.%$/file%")



:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
				 zipLevel="9" ioBufferSize="16" flushOnTXEnd="on"
			         dynafile="dynfile" dynaFileCacheSize="5"
				 asyncWriting="on")

if $msg contains "msgnum" then {
	set $/file = cnum($/file) + 1;
	if $/file >= 10 then {
		set $/file = 0;
	}
}
'
startup
start_tcpflood_async TCPFLOOD_PID TCPFLOOD_MARKER -m"$NUMMESSAGES"
for i in $(seq 0 20); do
	printf '\nsending HUP %d\n' $i
	issue_HUP
	./msleep 10
done
wait_tcpflood_async "$TCPFLOOD_PID" "$TCPFLOOD_MARKER"
shutdown_when_empty
wait_shutdown
ls -l ${RSYSLOG_OUT_LOG}.*
for f in "${RSYSLOG_OUT_LOG}".*; do
	echo unzipping $f
	gunzip < "$f" >> $RSYSLOG_OUT_LOG
done
seq_check
exit_test
