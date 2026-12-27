#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# ompgsql must not buffer a whole result set it never uses. The insert
# template returns about 1 GB (1024 rows of 1 MB) through a data-modifying
# CTE. After startup, the address-space limit of rsyslogd is raised by only
# 512 MB over its current size (works for ASan builds too, whose shadow memory
# is already mapped). Buffering the result then fails with out-of-memory and
# the insert is lost; streaming the rows one at a time keeps memory small.
# Oracle: the single message is stored (seq_check 0 0). The test drops and
# recreates the shared syslogtest database, so tests/Makefile.am serializes
# it in the pgsql .log chain. Linux-only (prlimit,
# /proc); needs the PostgreSQL service of the pgsql test family.
# PGSQL_LARGE_RESULT_YAML=1 configures the action through the YAML frontend
# (used by yaml-pgsql-large-result.sh).
. ${srcdir:=.}/diag.sh init
require_plugin ompgsql
if ! command -v prlimit >/dev/null 2>&1 || [ ! -r /proc/self/status ]; then
	echo "prlimit or /proc not available"
	skip_test
fi
psql -h localhost -U postgres -f ${srcdir}/testsuites/pgsql-basic.sql
generate_conf
add_conf '
template(name="pgtemplate" type="list" option.sql="on") {
	constant(value="WITH ins AS (INSERT INTO SystemEvents (SysLogTag) VALUES ('"'"'")
	property(name="msg")
	constant(value="'"'"') RETURNING 1) SELECT repeat('"'"'x'"'"', 1000000) FROM ins, generate_series(1, 1024)")
}
'
if [ "${PGSQL_LARGE_RESULT_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/ompgsql/.libs/ompgsql"
rulesets:
  - name: db
    actions:
      - type: ompgsql
        server: "127.0.0.1"
        db: syslogtest
        user: postgres
        pass: testbench
        template: pgtemplate
        action.resumeRetryCount: "0"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum" then call db
'
else
	add_conf '
module(load="../plugins/ompgsql/.libs/ompgsql")
if $msg contains "msgnum" then {
	action(type="ompgsql" server="127.0.0.1" db="syslogtest" user="postgres" pass="testbench"
		template="pgtemplate" action.resumeRetryCount="0")
}
'
fi
startup
pid=$(cat "$RSYSLOG_PIDBASE.pid")
vm_kb=$(awk '/^VmSize:/ {print $2}' /proc/$pid/status)
prlimit --pid "$pid" --as=$(( (vm_kb + 512 * 1024) * 1024 ))
injectmsg 0 1
shutdown_when_empty
wait_shutdown
psql -h localhost -U postgres -d syslogtest -f ${srcdir}/testsuites/pgsql-select-syslogtag.sql -t -A > $RSYSLOG_OUT_LOG
seq_check 0 0
psql -h localhost -U postgres -c 'DROP DATABASE IF EXISTS syslogtest;'
exit_test
