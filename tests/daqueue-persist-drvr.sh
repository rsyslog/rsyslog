#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Exercise an immediate shutdown with an unfinished main queue. A slow
# action creates a backlog, and each queue mode must leave its own spool
# format. After restart the output must contain each of the 10,000 IDs
# at least once. Replay of in-flight delivery is allowed. Missing or
# out-of-range IDs still fail the oracle.
# added 2009-05-27 by Rgerhards
# This file is part of the rsyslog project, released  under ASL 2.0
# uncomment for debugging support:
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10000
queue_type=$1
spool_dir="${RSYSLOG_DYNNAME}.spool"
generate_conf
add_conf '
$ModLoad ../plugins/imtcp/.libs/imtcp
$MainMsgQueueTimeoutShutdown 1
$MainMsgQueueSaveOnShutdown on
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

$ModLoad ../plugins/omtesting/.libs/omtesting

# set spool locations and switch queue to disk-only mode
$WorkDirectory '$RSYSLOG_DYNNAME'.spool
$MainMsgQueueFilename mainq
$IncludeConfig '${RSYSLOG_DYNNAME}'work-queuemode.conf

$template outfmt,"%msg:F,58:2%\n"
template(name="dynfile" type="string" string=`echo $RSYSLOG_OUT_LOG`) # trick to use relative path names!
:msg, contains, "msgnum:" ?dynfile;outfmt

$IncludeConfig '${RSYSLOG_DYNNAME}'work-delay.conf
'

#export RSYSLOG_DEBUG="debug nologfuncflow nostdout noprintmutexaction"
#export RSYSLOG_DEBUGLOG="log"

# prepare config
echo \$MainMsgQueueType $1 > ${RSYSLOG_DYNNAME}work-queuemode.conf
echo "*.*     :omtesting:sleep 0 1000" > ${RSYSLOG_DYNNAME}work-delay.conf

# inject 10000 msgs, so that DO hit the high watermark
startup
injectmsg
shutdown_immediate
wait_shutdown
if [ "$queue_type" = Disk ]; then
    check_mainq_spool
else
    [ -s "$spool_dir/mainq.segq/state" ] ||
        error_exit 1 "segmented DA save-on-shutdown did not persist state"
    content_check "RSYSLOG-DA-ENGINE-V1 segmentedDisk" "$spool_dir/mainq.da-engine"
fi
written=0
if [ -f "$RSYSLOG_OUT_LOG" ]; then
    written=$(wc -l < "$RSYSLOG_OUT_LOG")
fi
[ "$written" -lt "$NUMMESSAGES" ] ||
    error_exit 1 "queue drained before the first shutdown"
printf 'First shutdown left a backlog (%s of %s IDs written)\n' "$written" "$NUMMESSAGES"

echo "Enter phase 2, rsyslogd restart"

# restart engine and have rest processed
#remove delay
echo "#" > ${RSYSLOG_DYNNAME}work-delay.conf
startup
# The DA child can still be draining when the main queue looks empty.
wait_seq_check 0 $((NUMMESSAGES - 1)) -d
shutdown_when_empty
wait_shutdown
seq_check 0 $((NUMMESSAGES - 1)) -d
exit_test
