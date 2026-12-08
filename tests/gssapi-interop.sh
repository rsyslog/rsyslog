#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Compare reference legacy, candidate legacy and netstream senders and receivers using the same private MIT
# realm. Each cell requires exact in-order delivery and checks the sealed bit of
# every RFC 4121 Wrap token on the wire. The receiver must authenticate and
# unwrap the data before it can log the expected messages.
# Golden configs also run -N1 and verify legacy template bytes and directive
# ordering on both the reference and candidate when both builds are supplied.
# Run with --reference to exercise only the two legacy-to-legacy cells. If
# OLD_RSYSLOG points to a separate configured build, legacy endpoints execute
# there with its matching daemon, runtime, plugins and test helpers.
# Required CI mode must exercise all eighteen cells. Any prerequisite skip fails
# the job. RSYSLOG_TEST_GSSAPI_SUMMARY optionally receives only completed
# cell records (endpoint types, mode, message and Wrap counts, sealed flag).
summary=${RSYSLOG_TEST_GSSAPI_SUMMARY:-}
if [[ -n "$summary" ]]; then
	[[ "$summary" = /* ]] || summary="$PWD/$summary"
	: > "$summary" || exit 1
fi
if [[ "${RSYSLOG_TEST_GSSAPI_REQUIRED:-0}" = 1 ]]; then
	if [[ $# != 0 || "${TEST_RUN_TYPE:-}" = MOCK-OK ]]; then
		echo "The required GSSAPI job must run the full live matrix" >&2
		exit 1
	fi
	trap 'if [[ $? = 77 ]]; then echo "Missing required GSSAPI test prerequisite" >&2; exit 1; fi' EXIT
fi
. "${srcdir:=.}/diag.sh" init

for cmd in kdb5_util kadmin.local krb5kdc kinit; do
	if ! command -v "$cmd" >/dev/null; then
		echo "SKIP: $cmd is required for the isolated MIT Kerberos realm"
		skip_test
	fi
done
fixture_src=$(cd "$(dirname "$0")" && pwd) || exit 1
new_tests=$PWD
old_tests=$new_tests
if [ -n "${OLD_RSYSLOG:-}" ]; then
	old_tests=$(cd "$OLD_RSYSLOG/tests" && pwd) || exit 1
fi
cd "$old_tests" || exit 1
require_plugin imgssapi
require_plugin omgssapi
require_plugin imdiag
cd "$new_tests" || exit 1
if [ "${1:-}" != --reference ]; then
	require_plugin imgssapi
	require_plugin omgssapi
	require_plugin imtcp
	require_plugin imdiag
	require_plugin lmnsd_gssapi ../runtime
fi
export RSTB_FORCE_IPV4=1
export NUMMESSAGES=16

realm_dir=$(mktemp -d "${TMPDIR:-/tmp}/rsyslog-krb5.XXXXXXXX") || exit 1
export KRB5_CONFIG="$realm_dir/krb5.conf" KRB5_KDC_PROFILE="$realm_dir/kdc.conf"
export KRB5CCNAME="FILE:$realm_dir/client.ccache" KRB5_KTNAME="FILE:$realm_dir/service.keytab"
export KRB5RCACHEDIR="$realm_dir"
export KRB5_CLIENT_KTNAME="FILE:$realm_dir/sender.keytab"
unset KRB5RCACHENAME
kdc_pid=
observer_pid=
cleanup_realm() {
	for pid in "$observer_pid" "$kdc_pid"; do
		if [ -n "$pid" ]; then
			kill "$pid" 2>/dev/null || :
			wait "$pid" 2>/dev/null || :
		fi
	done
	rm -rf -- "$realm_dir"
}
trap cleanup_realm EXIT
trap 'exit 1' HUP INT TERM

# MIT krb5kdc requires a port in its config and publishes its PID after bind.
# Only this foreground child's PID authorizes a kinit using the fresh realm key.
# If another listener wins the port, retry that bind failure on a fresh port.
start_realm() {
	local attempt port principal pidfile kdclog deadline
	for attempt in 1 2 3; do
		port=$("$PYTHON" -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])') || return 1
		pidfile="$realm_dir/kdc.$attempt.pid"
		kdclog="$realm_dir/kdc.$attempt.log"
		cat > "$KRB5_CONFIG" <<KRB
[libdefaults]
 default_realm = RSYSLOG.TEST
 dns_lookup_kdc = false
 dns_lookup_realm = false
 dns_canonicalize_hostname = false
 qualify_shortname = ""
 rdns = false
 udp_preference_limit = 1
[realms]
 RSYSLOG.TEST = {
  kdc = 127.0.0.1:$port
 }
[logging]
 kdc = FILE:$kdclog
KRB
		cat > "$KRB5_KDC_PROFILE" <<KDC
[kdcdefaults]
 kdc_listen = ""
 kdc_tcp_listen = 127.0.0.1:$port
[realms]
 RSYSLOG.TEST = {
  database_name = $realm_dir/principal
  key_stash_file = $realm_dir/stash
  supported_enctypes = aes256-cts-hmac-sha1-96:normal
 }
KDC
		# For an unpacked KDC package, allow its private database plugin path.
		if [ -n "${RSYSLOG_TEST_KRB5_KDB_DIR:-}" ]; then
			printf '[dbmodules]\n db_module_dir = %s\n' "$RSYSLOG_TEST_KRB5_KDB_DIR" >> "$KRB5_KDC_PROFILE"
		fi
		if [ "$attempt" = 1 ]; then
			kdb5_util create -s -P rsyslog-test-only || return 1
			for principal in sender host/localhost; do
				kadmin.local -q "addprinc -randkey $principal" || return 1
			done
			kadmin.local -q "ktadd -k $realm_dir/sender.keytab sender" || return 1
			kadmin.local -q "ktadd -k $realm_dir/service.keytab host/localhost" || return 1
		fi
		(
			if [[ -n "${RSYSLOG_TEST_GSSAPI_PHASE_FD:-}" ]]; then
				exec {RSYSLOG_TEST_GSSAPI_PHASE_FD}>&-
			fi
			LC_ALL=C exec krb5kdc -n -P "$pidfile"
		) > "$realm_dir/kdc.stderr" 2>&1 &
		kdc_pid=$!
		deadline=$((SECONDS + 10))
		while kill -0 "$kdc_pid" 2>/dev/null; do
			if [[ -s "$pidfile" && "$(<"$pidfile")" = "$kdc_pid" ]]; then
				kinit -k -t "$realm_dir/sender.keytab" sender@RSYSLOG.TEST
				return $?
			fi
			if ((SECONDS >= deadline)); then
				echo "Timed out waiting for the test KDC to bind 127.0.0.1:$port" >&2
				return 1
			fi
			"$TESTTOOL_DIR/msleep" 100
		done
		wait "$kdc_pid" 2>/dev/null || :
		kdc_pid=
		if ! grep -Fq 'Address already in use - Cannot bind server socket' "$kdclog"; then
			cat "$realm_dir/kdc.stderr" >&2
			grep -F '(Error)' "$kdclog" >&2 || :
			return 1
		fi
		echo "Test KDC could not bind 127.0.0.1:$port (attempt $attempt of 3)" >&2
	done
	return 1
}

start_gss_instance() {
	local suite_deadline=$((TB_STARTTEST + TB_TEST_MAX_RUNTIME))
	startup "$@"
	# imdiag may publish its port before daemon activation publishes its PID.
	# Wait for this daemon now, even when earlier cells used the first 60 s of
	# the suite. Bound this readiness wait by the original suite deadline.
	local TB_STARTTEST remaining
	local TB_STARTUP_MAX_RUNTIME=$TB_STARTUP_MAX_RUNTIME
	TB_STARTTEST=$(date +%s)
	remaining=$((suite_deadline - TB_STARTTEST))
	((remaining > 0)) || error_exit "$TB_ERR_TIMEOUT"
	if ((remaining < TB_STARTUP_MAX_RUNTIME)); then TB_STARTUP_MAX_RUNTIME=$remaining; fi
	wait_rsyslog_instance_pid "${1:-}"
}

run_pair() {
	local sender=$1 receiver=$2 mode=$3 receiver_port observer_port
	local receiver_dir=$new_tests sender_dir=$new_tests
	if [ "$receiver" = legacy ]; then receiver_dir=$old_tests; fi
	if [ "$sender" = legacy ]; then sender_dir=$old_tests; fi
	cd "$receiver_dir" || exit 1
	echo "Testing $sender -> $receiver with $mode"
	RSYSLOG_DYNNAME="${test_prefix}_${sender}_${receiver}_${mode}"
	generate_conf
	if [ "$receiver" != netstream ]; then
		add_conf '
module(load="../plugins/imgssapi/.libs/imgssapi")
$InputGSSListenPortFileName '"$RSYSLOG_DYNNAME"'.port
$InputGSSServerRun 0'
	else
		add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'"$RSYSLOG_DYNNAME"'.port"
      streamDriver.name="gssapi" streamDriver.mode="1" streamDriver.authMode="'"$mode"'")'
	fi
	add_conf '
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "msgnum:" then action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")'
	# The acceptor has only its service keytab, the initiator only its ticket cache.
	KRB5CCNAME="FILE:$realm_dir/unused-cache" KRB5_CLIENT_KTNAME="FILE:$realm_dir/unused-keytab" start_gss_instance
	assign_file_content receiver_port "$RSYSLOG_DYNNAME.port"
	"$PYTHON" "$fixture_src/helpers/gssapi-wire.py" "$receiver_port" "$RSYSLOG_DYNNAME.proxy-port" "$mode" > "$realm_dir/wire-summary" &
	observer_pid=$!
	wait_file_exists_for_process "$RSYSLOG_DYNNAME.proxy-port" "$observer_pid" "$TB_TIMEOUT_STARTSTOP" "GSS wire observer"
	assign_file_content observer_port "$RSYSLOG_DYNNAME.proxy-port"

	cd "$sender_dir" || exit 1
	generate_conf 2
	if [ "$sender" != netstream ]; then
		add_conf '
module(load="../plugins/omgssapi/.libs/omgssapi")
$GSSMode '"$mode"'
:msg, contains, "msgnum:" :omgssapi:localhost:'"$observer_port" 2
	else
		add_conf '
if $msg contains "msgnum:" then action(type="omfwd" protocol="tcp" target="localhost" port="'"$observer_port"'"
    streamDriver.name="gssapi" streamDriver.mode="1" streamDriver.authMode="'"$mode"'")' 2
	fi
	KRB5_KTNAME="FILE:$realm_dir/unused-keytab" KRB5_CLIENT_KTNAME="FILE:$realm_dir/unused-keytab" start_gss_instance 2
	injectmsg2
	cd "$receiver_dir" || exit 1
	wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
	cd "$sender_dir" || exit 1
	shutdown_immediate 2
	wait_shutdown 2
	wait "$observer_pid" || error_exit 1
	observer_pid=
	cd "$receiver_dir" || exit 1
	shutdown_immediate
	wait_shutdown
	cmp_exact_file "$realm_dir/expected" "$RSYSLOG_OUT_LOG"
	printf 'GSS_INTEROP_PASS sender=%s receiver=%s mode=%s messages=%d %s\n' \
		"$sender" "$receiver" "$mode" "$NUMMESSAGES" "$(cat "$realm_dir/wire-summary")" >> "$realm_dir/cells"
	tail -1 "$realm_dir/cells"
	if [[ -n "$summary" ]]; then tail -1 "$realm_dir/cells" >> "$summary" || exit 1; fi
}

start_realm || error_exit 1
kadmin.local -q "addprinc -randkey rsyslogfixture/localhost" || error_exit 1
kadmin.local -q "ktadd -k $realm_dir/custom.keytab rsyslogfixture/localhost" || error_exit 1
# CI supplies a dedicated descriptor for this marker. The testbench's normal
# diagnostics can contain process listings and stay outside the CI job log.
if [[ -n "${RSYSLOG_TEST_GSSAPI_PHASE_FD:-}" ]]; then
	(cd "$new_tests/.." && devtools/ci-flake-phase.sh begin gssapi-interop custom) >&"$RSYSLOG_TEST_GSSAPI_PHASE_FD" || exit 1
	exec {RSYSLOG_TEST_GSSAPI_PHASE_FD}>&-
fi
if [ "${1:-}" != --reference ]; then
	./runtime_unit_gss_stream --realm || error_exit 1
fi
# Mixed listeners historically become plain after one idle second. Wait three
# seconds, longer than both that probe and the configured two-second GSS token
# deadline, then require an octet-counted plaintext message. A second client
# sends a leading NUL separately, waits past the selection timeout, then sends
# another frame. Exact distinct markers prove buffered bytes are not lost and
# an idle connection is not mistaken for an expired GSS exchange. A third
# fragmented plausible GSS header after the idle boundary must close, proving
# that it cannot be reclassified as plaintext. A two-byte plain frame plus EOF
# must also be delivered, even though its prefix is shorter than four bytes.
if [ "${1:-}" != --reference ]; then
    test_prefix=$RSYSLOG_DYNNAME
    RSYSLOG_DYNNAME="${test_prefix}_idle_plain"
    generate_conf
    add_conf '
module(load="../plugins/imgssapi/.libs/imgssapi")
$InputGSSServerPermitPlainTCP on
$InputGSSServerTokenIOTimeout 2
$InputGSSListenPortFileName '"$RSYSLOG_DYNNAME"'.port
$InputGSSServerRun 0
template(name="plainRaw" type="string" string="%rawmsg%\n")
if $msg contains "plain-marker" or $rawmsg == "Q" then action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="plainRaw")'
    start_gss_instance
    idle_port=
    assign_file_content idle_port "$RSYSLOG_DYNNAME.port"
    "$PYTHON" - "$idle_port" <<'PYCLIENT'
import socket, sys, time
with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=20) as peer:
    time.sleep(3)
    msg = b"<13>Dec  2 00:00:00 host app: delayed-plain-marker"
    peer.sendall(str(len(msg)).encode() + b" " + msg)
    peer.shutdown(socket.SHUT_WR)
with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=20) as peer:
    peer.sendall(b"\0")
    time.sleep(2)
    msg = b"<13>Dec  2 00:00:00 host app: split-plain-marker"
    peer.sendall(str(len(msg)).encode() + b" " + msg)
    peer.shutdown(socket.SHUT_WR)
with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=20) as peer:
    peer.sendall(b"\0")
    time.sleep(2)
    peer.sendall(b"\0\0\x04test")
    try:
        if peer.recv(1) != b"":
            raise AssertionError("delayed GSS prefix was not closed")
    except ConnectionResetError:
        pass
with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=20) as peer:
    peer.sendall(b"Q\n")
    peer.shutdown(socket.SHUT_WR)
PYCLIENT
    wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 3
    shutdown_when_empty
    wait_shutdown
    [[ $(grep -c 'delayed-plain-marker' "$RSYSLOG_OUT_LOG") = 1 ]] || error_exit 1
    [[ $(grep -c 'split-plain-marker' "$RSYSLOG_OUT_LOG") = 1 ]] || error_exit 1
    [[ $(grep -cx 'Q' "$RSYSLOG_OUT_LOG") = 1 ]] || error_exit 1
    RSYSLOG_DYNNAME=$test_prefix
fi
for ((i = 0; i < NUMMESSAGES; ++i)); do printf ' msgnum:%08d:\n' "$i"; done > "$realm_dir/expected"
test_prefix=$RSYSLOG_DYNNAME
. "$fixture_src/helpers/gssapi-legacy-config.sh"
for scenario in default shared reset; do
	if [[ "$old_tests" != "$new_tests" || "${1:-}" = --reference ]]; then
		(cd "$old_tests" && run_gss_config "$scenario" reference) || error_exit 1
	fi
	if [[ "${1:-}" != --reference ]]; then
		run_gss_config "$scenario" candidate || error_exit 1
	fi
done
peers=(legacy candidate netstream)
if [ "${1:-}" = --reference ]; then peers=(legacy); fi
for sender in "${peers[@]}"; do
	for receiver in "${peers[@]}"; do
		for mode in encryption integrity; do
			run_pair "$sender" "$receiver" "$mode"
		done
	done
done
# Each sender/receiver/mode tuple must appear once in the retained records.
expected_cells=18
if [ "${1:-}" = --reference ]; then expected_cells=2; fi
cells=$(wc -l < "$realm_dir/cells")
unique_cells=$(cut -d' ' -f2-4 "$realm_dir/cells" | sort -u | wc -l)
if ((cells != expected_cells || unique_cells != expected_cells)); then
	echo "Expected $expected_cells distinct GSSAPI interop cells, saw $cells records ($unique_cells distinct)"
	error_exit 1
fi
RSYSLOG_DYNNAME=$test_prefix
if [ "$old_tests" != "$new_tests" ]; then
	# Each build retains only its own instance files until both checks pass.
	rm -rf -- "$old_tests/$test_prefix"_*
fi
cd "$new_tests" || exit 1
exit_test
