#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# ommysql must never run two mysql_real_connect() calls at the same time:
# libmysqlclient reads its option files into process-wide state without a lock,
# and concurrent first connects can corrupt the heap.
#
# A preloaded probe replaces mysql_real_connect(), so no MySQL server is used.
# Part 1: four actions with their own queue workers connect for the same
# message. The probe holds each call for 500 ms, far longer than the workers
# need to start, so unserialized calls overlap. Success means that all four
# actions called connect and no call was logged as "overlap".
# Part 2: the probe holds the first call for 10 minutes and rsyslogd is stopped
# with short queue timeouts. Queues are shut down one after the other, so workers
# are cancelled both inside connect and while they wait for another action's
# connect. If a waiting worker could not be cancelled, or a cancelled connect did
# not let the next one in, shutdown would block. The oracle is that the shutdown
# ends within 60 seconds, which is far above the sum of the queue timeouts and
# far below the hold time.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
[ -f ../plugins/ommysql/.libs/ommysql.so ] || skip_test "ommysql not built"
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
export RSYSLOG_PRELOAD=.libs/libmysql_connect_preload.so
export RSYSLOG_MYSQL_CONNECT_LOG="$PWD/$RSYSLOG_DYNNAME.connects"

# $1: queue.timeoutShutdown, $2: queue.timeoutActionCompletion (both ms)
create_conf() {
	generate_conf
	add_conf 'module(load="../plugins/ommysql/.libs/ommysql")'
	for db in db1 db2 db3 db4; do
		add_conf '
:msg, contains, "msgnum:" action(type="ommysql" server="127.0.0.1" db="'$db'"
	uid="rsyslog" pwd="testbench" queue.type="linkedList"
	queue.timeoutShutdown="'$1'" queue.timeoutActionCompletion="'$2'")
'
	done
}

export RSYSLOG_MYSQL_CONNECT_HOLD_MS=500
create_conf 30000 30000
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
actions=$(awk '{print $2}' "$RSYSLOG_MYSQL_CONNECT_LOG" | sort -u | wc -l)
if [ "$actions" -ne 4 ]; then
	cat "$RSYSLOG_MYSQL_CONNECT_LOG"
	error_exit 1 "expected connects from 4 actions, got $actions"
fi
if grep -q '^overlap ' "$RSYSLOG_MYSQL_CONNECT_LOG"; then
	cat "$RSYSLOG_MYSQL_CONNECT_LOG"
	error_exit 1 "mysql_real_connect() calls ran concurrently"
fi

rm -f "$RSYSLOG_MYSQL_CONNECT_LOG"
export RSYSLOG_MYSQL_CONNECT_HOLD_MS=600000
create_conf 100 100
startup
injectmsg 0 1
wait_file_exists "$RSYSLOG_MYSQL_CONNECT_LOG"
shutdown_immediate
wait_shutdown "" 60
exit_test
