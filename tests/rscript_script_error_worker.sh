#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A single worker handles both messages. Only the first calls parse_time,
# so the second status must be clear despite the first conversion error.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
main_queue(queue.workerThreads="1")
template(name="status" type="string" string="%$.status%\n")
if $msg contains "msgnum:" then {
    if $msg contains "00000000" then set $.time = parse_time("unknown");
    set $.status = script_error();
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="status")
}'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown
export EXPECTED='1
0'
cmp_exact "$RSYSLOG_OUT_LOG"
exit_test
