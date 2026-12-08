# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# shellcheck shell=bash
# shellcheck disable=SC2154
# Run the same literal legacy configs on the reference and candidate build.
# Substitute only ephemeral ports and output paths; module names stay unchanged.
# Each authenticated connection checks its Wrap flags independently. Holding a
# real AP-REP beyond the pre-override 1 s timeout proves that earlier actions
# use the final or reset timeout. Ordered raw syslog bytes identify the actual
# template. The shared case checks the octet count, compression and explicit
# plaintext fallback. The reset case delays the real AP-REQ too, exercising the
# restored input timeout. imgssapi-maxsessions.sh checks active session limits;
# imgssapi-listen-port-file.sh checks the dynamic port with explicit plaintext.
render_gss_fixture() {
	sed -e "s/@RUN@/$RSYSLOG_DYNNAME/g" -e "s/@PORT_A@/$port_a/g" -e "s/@PORT_B@/$port_b/g" \
		"$fixture_src/testsuites/gssapi-legacy/$1.conf"
}

# Load the actual fixture before the generated testbench actions. A global
# reset in a production config must not inadvertently reset test instrumentation.
load_gss_fixture() {
	render_gss_fixture "$1" > "$RSYSLOG_DYNNAME.fragment" || error_exit 1
	# The optional internal-message capture implicitly needs RSYSLOG_FileFormat,
	# which reset removes. The imdiag startup and shutdown oracles remain active.
	sed '/^if \$syslogtag contains "rsyslogd" then action(/d' "${TESTCONF_NM}.conf" \
		>> "$RSYSLOG_DYNNAME.fragment" || error_exit 1
	mv "$RSYSLOG_DYNNAME.fragment" "${TESTCONF_NM}.conf" || error_exit 1
}

golden_observer() {
	local label=$1
	shift
	"$PYTHON" "$fixture_src/helpers/gssapi-wire.py" "$receiver_port" "$RSYSLOG_DYNNAME.$label.port" "$mode" "$@" \
		> "$RSYSLOG_DYNNAME.$label.wraps" &
	observer_pids+=("$!")
	wait_file_exists_for_process "$RSYSLOG_DYNNAME.$label.port" "$!" "$TB_TIMEOUT_STARTSTOP" "GSS observer $label"
}

check_gss_template() {
	local header=$1
	for ((i=0; i<NUMMESSAGES; ++i)); do printf '%s msgnum:%08d:\n' "$header" "$i"; done > "$RSYSLOG_DYNNAME.expected"
	cmp_exact_file "$RSYSLOG_DYNNAME.expected" "$RSYSLOG_OUT_LOG"
}

golden_listener() (
	local frontend=conf
	RSYSLOG_DYNNAME="${stem}_$1"
	if [[ "$scenario" = shared ]] && grep -q '^#define HAVE_LIBYAML 1' ../config.h; then
		generate_conf --yaml-only
		render_gss_fixture "input-$input" > "$RSYSLOG_DYNNAME.listener.conf" || error_exit 1
		add_yaml_conf 'include:'
		add_yaml_conf '  - path: "'"$RSYSLOG_DYNNAME"'.listener.conf"'
		frontend=yaml-include
	else
		generate_conf
		load_gss_fixture "input-$input"
	fi
	cat >> "$RSYSLOG_DYNNAME.listener-rules" <<RULES
template(name="goldenRaw" type="string" string="%rawmsg%\\n")
if \$msg contains "msgnum:" then action(type="omfile" file="$RSYSLOG_OUT_LOG" template="goldenRaw")
if \$msg contains "fixture-clear-probe" then action(type="omfile" file="$RSYSLOG_DYNNAME.plain" template="goldenRaw")
RULES
	if [[ "$frontend" = yaml-include ]]; then
		add_yaml_conf '  - path: "'"$RSYSLOG_DYNNAME"'.listener-rules"'
	else
		cat "$RSYSLOG_DYNNAME.listener-rules" >> "${TESTCONF_NM}.conf"
	fi
	rsyslogd_config_check || error_exit 1
	KRB5_KTNAME="FILE:$endpoint_keytab" KRB5CCNAME="FILE:$realm_dir/unused-cache" start_gss_instance
	wait_file_exists "$RSYSLOG_DYNNAME.port"
	[[ ! -e "$RSYSLOG_DYNNAME.discarded" ]] || error_exit 1
	echo "$frontend" > "$RSYSLOG_DYNNAME.ready"
	wait_file_exists "$stem.release"
	shutdown_immediate
	wait_shutdown
)

run_gss_config() (
	local scenario=$1 build=$2 port_a=0 port_b=0 receiver_port input=default mode=encryption observation
	local stem="${test_prefix}_golden_${scenario}" label pid frontend observed=unavailable
	local endpoint_keytab="$realm_dir/service.keytab" keepalive=off
	local -a observer_pids=() listeners=() lanes=(a)
	RSYSLOG_DYNNAME=$stem
	RSYSLOG_MODDIR="$RSYSLOG_MODDIR:../plugins/imgssapi/.libs:../plugins/omgssapi/.libs"
	if [[ "$scenario" = shared ]]; then
		input=custom mode=integrity keepalive=on lanes+=(b)
		endpoint_keytab="$realm_dir/custom.keytab"
	elif [[ "$scenario" = reset ]]; then
		input=reset
	fi
	stop_config_peers() {
		for pid in "${observer_pids[@]}"; do kill "$pid" 2>/dev/null || :; wait "$pid" 2>/dev/null || :; done
		echo "done" > "$stem.release"
		for pid in "${listeners[@]}"; do wait "$pid" || return 1; done
	}
	trap stop_config_peers EXIT
	for label in "${lanes[@]}"; do
		golden_listener "$label" &
		listeners+=("$!")
		wait_file_exists_for_process "${stem}_$label.ready" "$!" "$TB_TIMEOUT_STARTSTOP" "legacy listener $label"
		assign_file_content receiver_port "${stem}_$label.port"
		if [[ "$scenario" = reset ]]; then golden_observer "$label" --delay-first-request --delay-first-reply
		elif [[ "$scenario" = shared && "$label" = a ]]; then golden_observer "$label" --delay-first-reply
		elif [[ "$scenario" = shared && "$label" = b ]]; then golden_observer "$label" --octet-zlib
		else golden_observer "$label"
		fi
		assign_file_content "port_$label" "$stem.$label.port"
	done
	generate_conf
	if [[ "$scenario" = reset ]]; then
		cp "${TESTCONF_NM}.conf" "$stem.preamble" || error_exit 1
		load_gss_fixture output-reset-default
		if rsyslogd_config_check > "$stem.reset-validation" 2>&1; then
			observation=available
		elif grep -Fq "Could not find template 0 'RSYSLOG_TraditionalForwardFormat'" "$stem.reset-validation"; then
			observation=missing
		else
			cat "$stem.reset-validation" >&2
			error_exit 1
		fi
		printf 'GSS_LEGACY_CONFIG_OBSERVATION build=%s after_reset_builtin_template=%s\n' "$build" "$observation" | \
			tee -a "${RSYSLOG_TEST_GSSAPI_CONFIG_SUMMARY:-/dev/null}" || error_exit 1
		mv "$stem.preamble" "${TESTCONF_NM}.conf" || error_exit 1
	fi
	load_gss_fixture "output-$scenario"
	rsyslogd_config_check || error_exit 1
	KRB5_KTNAME="FILE:$realm_dir/unused-keytab" KRB5_CLIENT_KTNAME="FILE:$realm_dir/unused-keytab" start_gss_instance
	injectmsg
	for label in "${lanes[@]}"; do
		wait_file_lines --abort-on-oversize "${stem}_$label.out.log" "$NUMMESSAGES"
		assign_file_content receiver_port "${stem}_$label.port"
		# Linux ss additionally observes SO_KEEPALIVE on the accepted socket.
		if command -v ss >/dev/null && ss -Hton state established "sport = :$receiver_port" > "$stem.sockets" &&
			[[ -s "$stem.sockets" ]]; then
			if grep -q 'timer:(keepalive,' "$stem.sockets"; then observed=on; else observed=off; fi
			[[ "$observed" = "$keepalive" ]] || error_exit 1
		fi
	done
	shutdown_immediate
	wait_shutdown
	for pid in "${observer_pids[@]}"; do wait "$pid" || error_exit 1; done
	observer_pids=()
	if [[ "$scenario" = shared ]]; then
		local plain='<14>Mar  1 01:00:00 fixture plain: fixture-clear-probe'
		assign_file_content receiver_port "${stem}_a.port"
		"$PYTHON" -c 'import socket, sys; s = socket.create_connection(("127.0.0.1", int(sys.argv[1])));
s.sendall((sys.argv[2] + "\n").encode()); s.close()' "$receiver_port" "$plain" || error_exit 1
		wait_file_lines "${stem}_a.plain" 1
		EXPECTED=$plain cmp_exact "${stem}_a.plain"
	fi
	stop_config_peers || error_exit 1
	trap - EXIT
	for label in "${lanes[@]}"; do
		RSYSLOG_OUT_LOG="${stem}_$label.out.log"
		if [[ "$scenario" = reset ]]; then
			check_gss_template '<14>Mar  1 01:00:00 fixture reset:'
		elif [[ "$scenario" = default ]]; then
			check_gss_template '<167>Mar  1 01:00:00 192.0.2.8 tag'
		elif [[ "$label" = a ]]; then
			check_gss_template '<14>Mar  1 01:00:00 fixture early:'
		else
			check_gss_template '<14>Mar  1 01:00:00 fixture explicit: compressible-AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
		fi
	done
	frontend=$(cat "${stem}_a.ready")
	printf 'GSS_LEGACY_CONFIG_PASS build=%s case=%s config=N1 input=%s actions=%d mode=%s keepalive=%s messages=%d\n' \
		"$build" "$scenario" "$frontend" "${#lanes[@]}" "$mode" "$observed" "$((NUMMESSAGES * ${#lanes[@]}))" |
		tee -a "${RSYSLOG_TEST_GSSAPI_CONFIG_SUMMARY:-/dev/null}"
)
