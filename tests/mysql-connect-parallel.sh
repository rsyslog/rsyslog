#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# libmysqlclient reads its option files into process-wide state without a lock,
# and concurrent reads can corrupt the heap. ommysql must therefore read them one
# worker at a time, before the real connect of each handle. The real connects
# must still run in parallel: a server that does not answer must not delay the
# connects of other actions.
#
# A preloaded probe replaces mysql_real_connect(), so no MySQL server is used.
# See mysql-connect-preload.c for the log lines.
# Part 1: four actions with their own queue workers connect for the same
# message. The probe holds each read for 100 ms, so unserialized reads overlap.
# It holds each real connect until all four are inside at the same time, for at
# most 20 seconds, which is only reached when connects wait for each other.
# Success means: no overlapping read, no connect without a read before it, and
# all four actions connected in parallel.
# Part 2: every connect blocks for 10 minutes and rsyslogd is stopped with short
# queue timeouts. All four actions must reach their connect, and the workers must
# be cancellable there. The oracle is that the shutdown ends within 60 seconds,
# which is far above the sum of the queue timeouts and far below the hold time.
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

# $1: a log line type; prints the number of different actions that logged it
count_actions() {
	awk -v what="$1" '$1 == what {print $2}' "$RSYSLOG_MYSQL_CONNECT_LOG" | sort -u | wc -l
}

export RSYSLOG_MYSQL_CONNECT_PEERS=4
create_conf 30000 30000
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
actions=$(count_actions connect-parallel)
if [ "$actions" -ne 4 ] || grep -q '^connect-alone ' "$RSYSLOG_MYSQL_CONNECT_LOG"; then
	cat "$RSYSLOG_MYSQL_CONNECT_LOG"
	error_exit 1 "expected parallel connects from 4 actions, got $actions"
fi
if grep -q '^read-overlap \|^connect-unread ' "$RSYSLOG_MYSQL_CONNECT_LOG"; then
	cat "$RSYSLOG_MYSQL_CONNECT_LOG"
	error_exit 1 "option files were not read by one worker at a time before the connect"
fi

rm -f "$RSYSLOG_MYSQL_CONNECT_LOG"
export RSYSLOG_MYSQL_CONNECT_PEERS=0
create_conf 100 100
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_MYSQL_CONNECT_LOG" 8
shutdown_immediate
wait_shutdown "" 60
actions=$(count_actions connect-hang)
if [ "$actions" -ne 4 ]; then
	cat "$RSYSLOG_MYSQL_CONNECT_LOG"
	error_exit 1 "expected 4 actions inside connect, got $actions"
fi
exit_test
