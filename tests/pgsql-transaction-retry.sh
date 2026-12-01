#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify that a PostgreSQL error on the second row rolls back and retries the
# initial two-row transaction. Sequences survive rollback and show that the
# first row was attempted twice and the second failed exactly once. Both rows
# must be stored once, including if rsyslog retries them individually.
# The dequeue timeout only bounds a failed setup. The row and attempt counts
# are the oracle.
. "${srcdir:=.}/diag.sh" init
require_plugin ompgsql

db="pgsql_retry_$RSYSLOG_DYNNAME"

pg() {
	psql -X -q -v ON_ERROR_STOP=1 -h localhost -U postgres "$@"
}

pg -c "CREATE DATABASE \"$db\"" || error_exit 1

# Register cleanup only once this invocation owns the database.
test_error_exit_handler() {
	local pid
	if pid=$(cat "$RSYSLOG_PIDBASE.pid" 2>/dev/null); then
		kill "$pid" 2>/dev/null || :
		wait "$pid" 2>/dev/null || :
	fi
	pg -c "DROP DATABASE IF EXISTS \"$db\" WITH (FORCE)"
}

pg -d "$db" <<'SQL' || error_exit 1
CREATE TABLE retry_messages (message text PRIMARY KEY);
CREATE SEQUENCE first_row_attempts;
CREATE SEQUENCE second_row_attempts;
CREATE FUNCTION retry_once() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    IF NEW.message LIKE '%00000000%' THEN
        PERFORM nextval('first_row_attempts');
    ELSIF NEW.message LIKE '%00000001%' THEN
        IF nextval('second_row_attempts') = 1 THEN
            RAISE EXCEPTION 'retry test' USING ERRCODE = '40001';
        END IF;
    END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER retry_once BEFORE INSERT ON retry_messages FOR EACH ROW EXECUTE FUNCTION retry_once();
SQL

generate_conf
add_conf '
module(load="../plugins/ompgsql/.libs/ompgsql")
template(name="retrySQL" type="list" option.stdsql="on") {
	constant(value="INSERT INTO retry_messages(message) VALUES ('"'"'")
	property(name="msg")
	constant(value="'"'"')")
}
if $msg contains "msgnum:" then {
	action(type="ompgsql" server="127.0.0.1" db="'"$db"'" user="postgres" pass="testbench"
		template="retrySQL" queue.type="linkedList" queue.workerThreads="1"
		queue.dequeueBatchSize="2" queue.minDequeueBatchSize="2"
		queue.minDequeueBatchSize.timeout="30000"
		action.resumeRetryCount="-1" action.resumeInterval="1")
}
'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown

pg -d "$db" -tA -c 'SELECT count(*) FROM retry_messages' > "$RSYSLOG_OUT_LOG" ||
	error_exit 1
content_check --regex '^2$' "$RSYSLOG_OUT_LOG"
pg -d "$db" -tA -c 'SELECT a.last_value, b.last_value FROM first_row_attempts a, second_row_attempts b' \
	> "$RSYSLOG_OUT_LOG" || error_exit 1
content_check --regex '^2[|]2$' "$RSYSLOG_OUT_LOG"
pg -c "DROP DATABASE \"$db\"" || error_exit 1
exit_test
