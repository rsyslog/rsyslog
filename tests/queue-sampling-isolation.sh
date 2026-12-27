#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Global action queues must sample independently. A single main worker submits
# each ID to A then B. With one shared position, A starves and B gets every ID.
# Check the exact files after drain and close. Both interval-2 queues keep IDs
# 1, 3, 5. An interval-1 peer must pass all six IDs without resetting A.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf 'global(abortOnUncleanConfig="on")'
if [ "${1:-}" = --yaml ]; then
	require_yaml_support
	sed "s|@DYNNAME@|$RSYSLOG_DYNNAME|g" "$srcdir/testsuites/yaml-queue-sampling-isolation.yaml" \
		> "$RSYSLOG_DYNNAME.yaml" || error_exit 1
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
call sampling
'
else
	add_conf '
main_queue(queue.workerThreads="1")
template(name="ids" type="string" string="%msg:F,58:2%\n")

if $msg contains "msgnum:0000000" then {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.equal-a" template="ids"
           queue.type="FixedArray" queue.workerThreads="1" queue.samplingInterval="2")
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.equal-b" template="ids"
           queue.type="FixedArray" queue.workerThreads="1" queue.samplingInterval="2")
}
if $msg contains "msgnum:0000001" then {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.mixed-a" template="ids"
           queue.type="FixedArray" queue.workerThreads="1" queue.samplingInterval="2")
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.mixed-b" template="ids"
           queue.type="FixedArray" queue.workerThreads="1" queue.samplingInterval="1")
}
'
fi
startup
injectmsg 0 6
injectmsg 10 6
shutdown_when_empty
wait_shutdown

export EXPECTED=$'00000001\n00000003\n00000005'
cmp_exact "$RSYSLOG_DYNNAME.equal-a"
cmp_exact "$RSYSLOG_DYNNAME.equal-b"
export EXPECTED=$'00000011\n00000013\n00000015'
cmp_exact "$RSYSLOG_DYNNAME.mixed-a"
export EXPECTED=$'00000010\n00000011\n00000012\n00000013\n00000014\n00000015'
cmp_exact "$RSYSLOG_DYNNAME.mixed-b"
exit_test
