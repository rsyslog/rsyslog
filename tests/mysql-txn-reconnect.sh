#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# If the connection is lost in the middle of a transaction, the server rolls
# back what it got so far. ommysql must then hand the whole batch back to the
# queue, not continue with the current statement on a new connection.
#
# A preloaded replacement for the client library calls is used, so no MySQL
# server is needed (see mysql-txn-reconnect-preload.c). It lets the second data
# statement fail once with "lost connection". The three messages form one batch:
# the queue waits up to 10 seconds for that number before it starts.
# Oracle: the log of statements. The failed connection 1 has no commit, and every
# message is part of a committed transaction on connection 2. How the replay is
# split into transactions is up to the action queue: it may retry the messages
# of a failed batch one by one.
. ${srcdir:=.}/diag.sh init
[ -f ../plugins/ommysql/.libs/ommysql.so ] || skip_test "ommysql not built"
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
export RSYSLOG_PRELOAD=.libs/libmysql_txn_reconnect_preload.so
export RSYSLOG_MYSQL_TXN_LOG="$PWD/$RSYSLOG_DYNNAME.txn"
generate_conf
add_conf '
module(load="../plugins/ommysql/.libs/ommysql")
template(name="stmt" type="string" option.sql="on" string="%msg:F,58:2%")
:msg, contains, "msgnum:" action(type="ommysql" server="127.0.0.1" db="db"
	uid="rsyslog" pwd="testbench" template="stmt"
	action.resumeInterval="1" action.resumeRetryCount="-1"
	queue.type="linkedList" queue.workerThreads="1" queue.dequeueBatchSize="3"
	queue.minDequeueBatchSize="3" queue.minDequeueBatchSize.timeout="10000")
'
startup
injectmsg 0 3
shutdown_when_empty
wait_shutdown
# awk: remember the statements of the open transaction, print them on commit
export EXPECTED='2 00000000
2 00000001
2 00000002'
awk '/START TRANSACTION$/ {n = 0; next}
     /COMMIT$/ {for (i = 0; i < n; ++i) print stmt[i]; n = 0; next}
     {stmt[n++] = $0}' "$RSYSLOG_MYSQL_TXN_LOG" > "$RSYSLOG_DYNNAME.committed"
cat "$RSYSLOG_MYSQL_TXN_LOG"
content_check "1 00000001 LOST" "$RSYSLOG_MYSQL_TXN_LOG"
cmp_exact "$RSYSLOG_DYNNAME.committed"
exit_test
