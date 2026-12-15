#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify imjournal enforces explicit size limits after libsystemd returns an
# entry: JSON values are capped at maxMessageSize, the complete tag stays within
# CONF_TAG_MAXSIZE without cutting control escapes, and many structured fields
# stay within the total per-entry budget. An accepted oversized MESSAGE proves
# the generic input policy remains authoritative. File polling is the completion
# oracle; the timeout only bounds failure on journal-hosted runners.
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh require-journalctl

MARKER="IMJOURNAL-FIELD-BOUNDS-$RSYSLOG_DYNNAME"
MANYMARKER="IMJOURNAL-MANY-FIELDS-$RSYSLOG_DYNNAME"
READYMARKER="IMJOURNAL-BOUNDS-READY-$RSYSLOG_DYNNAME"
LENGTH_FILE="$RSYSLOG_OUT_LOG.lengths"
JSON_FILE="$RSYSLOG_OUT_LOG.json"
READY_FILE="$RSYSLOG_OUT_LOG.ready"

wait_contains() {
	file="$1"
	needle="$2"
	deadline=$(( $(date +%s) + 60 ))
	while [ "$(date +%s)" -le "$deadline" ]; do
		if [ -f "$file" ] && grep -Fq -- "$needle" "$file"; then
			return 0
		fi
		$TESTTOOL_DIR/msleep 200
	done
	return 1
}

wait_for_journal_marker() {
	# imjournal may reload its journal view immediately after rsyslog startup;
	# repeat unique probes until the output file proves the input consumed one.
	# Uniqueness also prevents journald's repeated-message suppression.
	deadline=$(( $(date +%s) + 60 ))
	while [ "$(date +%s)" -le "$deadline" ]; do
		./journal_print --fields-hex "$READYMARKER-$(date +%s%N)" 7265616479 31 || return 2
		$TESTTOOL_DIR/msleep 500
		if [ -f "$READY_FILE" ] && grep -Fq -- "$READYMARKER" "$READY_FILE"; then
			return 0
		fi
	done
	return 1
}

if [ "${IMJOURNAL_BOUNDS_YAML:-0}" -eq 1 ]; then
	require_yaml_support
	generate_conf
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
template(name="lengths" type="string"
         string="MARK=%$.mark% MSGLEN=%$.msglen% TAGLEN=%$.taglen% IDLEN=%$.idlen% PIDLEN=%$.pidlen% BIGLEN=%$.biglen%\n")
template(name="json" type="string" string="%$!%\n")
if $msg contains "'$READYMARKER'" then {
	action(type="omfile" file="'$READY_FILE'")
	stop
}
if ($msg contains "'$MARKER'") and ($!BIGFIELD != "") then {
	set $.mark = "'$MARKER'";
	set $.msglen = strlen($msg);
	set $.taglen = strlen($syslogtag);
	set $.idlen = strlen($!SYSLOG_IDENTIFIER);
	set $.pidlen = strlen($!SYSLOG_PID);
	set $.biglen = strlen($!BIGFIELD);
	action(type="omfile" file="'$LENGTH_FILE'" template="lengths")
	stop
}
if $msg contains "'$MANYMARKER'" then {
	action(type="omfile" file="'$JSON_FILE'" template="json")
	stop
}
'
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
global:
  maxMessageSize: "1024"
  oversizemsg.input.mode: "accept"
modules:
  - load: "../plugins/imjournal/.libs/imjournal"
    IgnorePreviousMessages: "on"
    RateLimit.Burst: "1000000"
YAMLEOF
else
	generate_conf
	add_conf '
global(maxMessageSize="1024" oversizemsg.input.mode="accept")
module(load="../plugins/imjournal/.libs/imjournal" IgnorePreviousMessages="on"
       RateLimit.Burst="1000000")
template(name="lengths" type="string"
         string="MARK=%$.mark% MSGLEN=%$.msglen% TAGLEN=%$.taglen% IDLEN=%$.idlen% PIDLEN=%$.pidlen% BIGLEN=%$.biglen%\n")
template(name="json" type="string" string="%$!%\n")
if $msg contains "'$READYMARKER'" then {
	action(type="omfile" file="'$READY_FILE'")
	stop
}
if ($msg contains "'$MARKER'") and ($!BIGFIELD != "") then {
	set $.mark = "'$MARKER'";
	set $.msglen = strlen($msg);
	set $.taglen = strlen($syslogtag);
	set $.idlen = strlen($!SYSLOG_IDENTIFIER);
	set $.pidlen = strlen($!SYSLOG_PID);
	set $.biglen = strlen($!BIGFIELD);
	action(type="omfile" file="'$LENGTH_FILE'" template="lengths")
	stop
}
if $msg contains "'$MANYMARKER'" then {
	action(type="omfile" file="'$JSON_FILE'" template="json")
	stop
}
'
fi
startup

wait_for_journal_marker
ready_rc=$?
if [ "$ready_rc" -eq 2 ]; then
	printf 'SKIP: journal write failed for readiness probe\n'
	shutdown_when_empty
	wait_shutdown
	exit 77
fi
if [ "$ready_rc" -ne 0 ]; then
	printf 'SKIP: imjournal readiness probe not observed\n'
	shutdown_when_empty
	wait_shutdown
	exit 77
fi

./journal_print --sized-fields "$MARKER" 4096 4096 4096 4096
./journal_print --many-fields "$MANYMARKER" 100 1024

wait_contains "$LENGTH_FILE" "$MARKER" || error_exit 1
wait_file_lines "$JSON_FILE" 1

shutdown_when_empty
wait_shutdown

printf '%s\n' "MARK=$MARKER MSGLEN=4096 TAGLEN=511 IDLEN=1024 PIDLEN=1024 BIGLEN=1024" > "$RSYSLOG_DYNNAME.expected"
cmp "$RSYSLOG_DYNNAME.expected" "$LENGTH_FILE" || error_exit 1

json_size=$(wc -c < "$JSON_FILE")
test "$json_size" -gt 1024 || error_exit 1
test "$json_size" -le 18000 || error_exit 1
# Client fields must not consume the bounded JSON budget before journald's
# protected actor credentials are copied.
grep -Eq '"_PID":[[:space:]]*"' "$JSON_FILE" || error_exit 1
grep -Eq '"_UID":[[:space:]]*"' "$JSON_FILE" || error_exit 1
grep -Eq '"_GID":[[:space:]]*"' "$JSON_FILE" || error_exit 1
exit_test
