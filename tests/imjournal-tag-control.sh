#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that binary journal identifier and PID values cannot inject physical
# file lines or LF-delimited forwarding frames through the syslog tag. The
# exact tag oracle covers LF, CR, TAB, DEL, NUL, UTF-8, and an ordinary ASCII
# control entry while parser message escaping is disabled. Readiness and
# completion use output-file oracles; no fixed sleep determines success.
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh require-journalctl

TESTMARKER="IMJOURNAL-TAG-CONTROL-$RSYSLOG_DYNNAME"
ASCIIMARKER="$TESTMARKER-ASCII"
READYMARKER="IMJOURNAL-TAG-READY-$RSYSLOG_DYNNAME"
FORGEDMARKER="FORGED-3W8V-$RSYSLOG_DYNNAME"
LOCAL_FILE="$RSYSLOG_OUT_LOG.local"
TAG_FILE="$RSYSLOG_OUT_LOG.tag"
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

to_hex() {
	printf '%s' "$1" | od -An -tx1 | tr -d ' \n'
}

# Receiver instance: a vulnerable sender would create an extra LF-delimited
# frame containing FORGEDMARKER. A safe sender produces exactly one frame.
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0"
       listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="raw" type="string" string="%rawmsg%\n")
if ($rawmsg contains "'$TESTMARKER'") or ($rawmsg contains "'$FORGEDMARKER'") then {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="raw")
}
'
startup
RCVR_PORT=$TCPFLOOD_PORT

# Sender instance: default omfile and omfwd templates are intentional parts of
# the security oracle. A separate tag-only action provides an exact byte oracle.
generate_conf 2
add_conf '
global(parser.escapeControlCharactersOnReceive="off"
       parser.escapeControlCharacterTab="off"
       parser.escapeControlCharactersCStyle="off")
module(load="../plugins/imjournal/.libs/imjournal" IgnorePreviousMessages="on"
       RateLimit.Burst="1000000")
template(name="tagonly" type="string" string="%syslogtag%\n")
if $msg contains "'$READYMARKER'" then {
	action(type="omfile" file="'$READY_FILE'")
	stop
}
if $msg contains "'$TESTMARKER'" then {
	action(type="omfile" file="'$LOCAL_FILE'")
	action(type="omfile" file="'$TAG_FILE'" template="tagonly")
	action(type="omfwd" target="127.0.0.1" protocol="tcp" port="'$RCVR_PORT'")
	stop
}
' 2
startup 2

./journal_print "$READYMARKER" || {
	printf 'SKIP: journal write failed for readiness probe\n'
	shutdown_when_empty 2
	shutdown_when_empty
	wait_shutdown 2
	wait_shutdown
	exit 77
}
if ! wait_contains "$READY_FILE" "$READYMARKER"; then
	printf 'SKIP: imjournal readiness probe not observed\n'
	shutdown_when_empty 2
	shutdown_when_empty
	wait_shutdown 2
	wait_shutdown
	exit 77
fi

identifier_hex="$(to_hex 'source')0a$(to_hex "<34>Nov 15 00:00:00 forgedhost $FORGEDMARKER")0d097f00c3a9"
pid_hex="$(to_hex '12')0a$(to_hex "PID-$FORGEDMARKER")0d097f00c3a9"
./journal_print --fields-hex "$TESTMARKER" "$identifier_hex" "$pid_hex"
./journal_print --fields-hex "$ASCIIMARKER" "$(to_hex 'plainapp')" "$(to_hex '123')"

wait_contains "$LOCAL_FILE" "$TESTMARKER" || error_exit 1
wait_contains "$LOCAL_FILE" "$ASCIIMARKER" || error_exit 1
wait_contains "$RSYSLOG_OUT_LOG" "$TESTMARKER" || error_exit 1
wait_contains "$RSYSLOG_OUT_LOG" "$ASCIIMARKER" || error_exit 1

shutdown_when_empty 2
shutdown_when_empty
wait_shutdown 2
wait_shutdown

test "$(wc -l < "$LOCAL_FILE")" -eq 2 || error_exit 1
test "$(wc -l < "$RSYSLOG_OUT_LOG")" -eq 2 || error_exit 1

utf8_eacute=$(printf '\303\251')
expected_tag="source#012<34>Nov 15 00:00:00 forgedhost ${FORGEDMARKER}#015#011#177 ${utf8_eacute}[12#012PID-${FORGEDMARKER}#015#011#177 ${utf8_eacute}]:"
printf '%s\n' "$expected_tag" > "$RSYSLOG_DYNNAME.expected-tag"
printf '%s\n' 'plainapp[123]:' >> "$RSYSLOG_DYNNAME.expected-tag"
cmp "$RSYSLOG_DYNNAME.expected-tag" "$TAG_FILE" || error_exit 1

# Raw C0 controls and DEL must not remain in the assembled tag output. The
# trailing line feed belongs to the output template and is excluded here.
tr -d '\n' < "$TAG_FILE" | LC_ALL=C grep -q '[[:cntrl:]]' && error_exit 1
content_check "$TESTMARKER" "$LOCAL_FILE"
check_not_present '^<34>Nov 15 00:00:00' "$RSYSLOG_OUT_LOG"
exit_test
