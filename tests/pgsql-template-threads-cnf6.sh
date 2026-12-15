#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# Test of the PostgreSQL output module: ompgsql RainerScript action with a
# custom SQL template and four action-queue worker threads. 5000 messages are
# injected and must all be stored.
#
# Needs a PostgreSQL server reachable on localhost with a trusted "postgres"
# superuser (as provided by the CI service setup). Oracle: the rows read back
# from the database must form the complete sequence 0..4999 (seq_check);
# nothing depends on timing because shutdown_when_empty drains the queue.
. ${srcdir:=.}/diag.sh init
require_plugin ompgsql

db=syslogtest
sql_dir="$srcdir/testsuites"

# quiet psql wrapper that stops with a failure status on any SQL error
pg() {
	psql -X -q -v ON_ERROR_STOP=1 -h localhost -U postgres "$@"
}
drop_test_db() {
	pg -c "DROP DATABASE IF EXISTS $db;"
}
test_error_exit_handler() {
	# stop rsyslogd first: its open ompgsql connection would make DROP DATABASE fail
	if [ -f "$RSYSLOG_PIDBASE.pid" ]; then
		kill "$(cat "$RSYSLOG_PIDBASE.pid")" 2>/dev/null
		for i in 1 2 3 4 5 6 7 8 9 10; do
			[ -f "$RSYSLOG_PIDBASE.pid" ] || break
			$TESTTOOL_DIR/msleep 500
		done
	fi
	drop_test_db
}

pg -f "$sql_dir/pgsql-basic.sql" || error_exit 1

generate_conf
add_conf '
# the message text goes into the SysLogTag column, which proves that the
# custom template (and not the default one) produced the INSERT
template(name="pgtemplate" type="string" option.sql="on"
	string="INSERT INTO SystemEvents (SysLogTag) VALUES ('"'"'%msg%'"'"')")

module(load="../plugins/ompgsql/.libs/ompgsql")
if $msg contains "msgnum" then {
	action(type="ompgsql"
		server="127.0.0.1" db="syslogtest" user="postgres" pass="testbench"
		template="pgtemplate" queue.workerthreads="4")
}
'
startup
injectmsg 0 5000
shutdown_when_empty
wait_shutdown
# read the stored rows back into the output log for the sequence check
pg -d $db -t -A -f "$sql_dir/pgsql-select-syslogtag.sql" > $RSYSLOG_OUT_LOG || error_exit 1
seq_check 0 4999

drop_test_db
exit_test
