#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Validates how omrelp and imrelp treat tls="on" without tls.authmode. In this
# setup the peer is not reliably authenticated, even if tls.cacert is set.
# Policy under test, following global(compatibility.defaults.secure=...):
# - strict: the configuration is rejected. The error names the input or action,
#   the reason and what the administrator can do
# - warn (default): validation succeeds and a warning with the same content is given
# - backward-compatible: validation succeeds without a warning
# - an explicit mode, "anon" included, is accepted in strict mode
# - tls="off" is not affected by the check.
# - late-strict: the global() with strict follows the input or action. The
#   result must be the same as with strict at the top.
# - reset-strict: like late-strict, with $ResetConfigVariables in between, which
#   must not make rsyslogd forget the input or action (RainerScript only).
# Oracle: rsyslogd -N1 exit status and its diagnostics; no runtime traffic.
# RELP_AUTHMODE_YAML=YES writes the same configurations for the YAML frontend
# (yaml-relp-tls-authmode-unset.sh). translate_conf_to_yaml() cannot be used:
# it needs a configuration that is accepted.
. ${srcdir:=.}/diag.sh init
require_plugin imrelp
require_plugin omrelp
ext=conf
if [ "${RELP_AUTHMODE_YAML:-}" = YES ]; then
	require_yaml_support
	ext=yaml
fi

no_authmode='without tls.authmode'
strict_error='refused because of global(compatibility.defaults.secure="strict"). To solve this, do one of the following'
solution='set tls.authmode="name", tls.cacert to the file of your CA and tls.permittedpeer'

# $1 = policy, $2 = omrelp|imrelp, $3 = TLS parameters in RainerScript syntax
write_yaml_config() {
	local params
	echo 'version: 2'
	if [ "$1" != default ] && [ "$1" != late-strict ]; then
		echo 'global:'
		echo "  compatibility.defaults.secure: \"$1\""
	fi
	echo 'modules:'
	echo "  - load: \"../plugins/$2/.libs/$2\""
	params=$(printf '%s\n' "$3" | tr ' ' '\n' | sed 's/=/: /')
	if [ "$2" = imrelp ]; then
		echo 'inputs:'
		echo '  - type: imrelp'
		echo '    port: "0"'
		echo '    ruleset: main'
		printf '%s\n' "$params" | sed 's/^/    /'
	fi
	echo 'rulesets:'
	echo '  - name: main'
	echo '    actions:'
	if [ "$2" = omrelp ]; then
		echo '      - type: omrelp'
		echo '        target: "127.0.0.1"'
		echo '        port: "2514"'
		printf '%s\n' "$params" | sed 's/^/        /'
	fi
	echo '      - type: omfile'
	echo '        file: "/dev/null"'
	if [ "$1" = late-strict ]; then
		echo 'global:'
		echo '  compatibility.defaults.secure: "strict"'
	fi
}

# $1 = policy, $2 = omrelp|imrelp, $3 = TLS parameters
write_rainerscript_config() {
	case "$1" in default | late-strict | reset-strict) ;; *) echo "global(compatibility.defaults.secure=\"$1\")" ;; esac
	echo "module(load=\"../plugins/$2/.libs/$2\")"
	if [ "$2" = omrelp ]; then
		echo "action(type=\"omrelp\" target=\"127.0.0.1\" port=\"2514\" $3)"
	else
		echo "input(type=\"imrelp\" port=\"0\" $3)"
	fi
	echo 'action(type="omfile" file="/dev/null")'
	if [ "$1" = reset-strict ]; then
		echo '$ResetConfigVariables'
		# the reset also clears the number of actions and the built-in templates
		echo 'template(name="t" type="string" string="%msg%\n")'
		echo 'action(type="omfile" file="/dev/null" template="t")'
	fi
	case "$1" in late-strict | reset-strict) echo 'global(compatibility.defaults.secure="strict")' ;; esac
}

# $1 = policy, $2 = omrelp|imrelp, $3 = config name, $4 = TLS parameters
# $5 = expected result (ok|fail)
run_check() {
	local cfg="${RSYSLOG_DYNNAME}.$1.$2.$3.$ext"
	log="$cfg.log"
	if [ "$ext" = yaml ]; then
		write_yaml_config "$1" "$2" "$4" >"$cfg"
	else
		write_rainerscript_config "$1" "$2" "$4" >"$cfg"
	fi
	../tools/rsyslogd -C -N1 -M"${RSYSLOG_MODDIR}" -f"$cfg" >"$log" 2>&1
	local rc=$?
	if { [ "$5" = ok ] && [ $rc -ne 0 ]; } || { [ "$5" = fail ] && [ $rc -eq 0 ]; }; then
		echo "FAIL: expected $cfg to $5 validation (rc=$rc)"
		cat "$cfg" "$log"
		error_exit 1
	fi
}

ca="tls=\"on\" tls.cacert=\"$srcdir/tls-certs/ca.pem\""
for mod in omrelp imrelp; do
	if [ $mod = omrelp ]; then
		object='omrelp action (target "127.0.0.1", port "2514"): tls="on"'
	else
		object='imrelp input (port "0"): tls="on"'
	fi
	for params in 'tls="on"' "$ca"; do
		run_check strict $mod unset "$params" fail
		content_check "$object $no_authmode" "$log"
		content_check "$strict_error" "$log"
		content_check "$solution" "$log"

		run_check late-strict $mod unset "$params" fail
		content_check "$object $no_authmode" "$log"
		content_check "$solution" "$log"
		content_check 'comes after an input or action that it does not permit' "$log"

		for policy in default warn; do
			run_check $policy $mod unset "$params" ok
			content_check "$object $no_authmode" "$log"
			content_check "$solution" "$log"
		done

		run_check backward-compatible $mod unset "$params" ok
		check_not_present "$no_authmode" "$log"
	done

	if [ "$ext" = conf ]; then
		run_check reset-strict $mod unset "$ca" fail
		content_check 'comes after an input or action that it does not permit' "$log"
	fi

	for mode in anon name fingerprint certvalid; do
		run_check strict $mod $mode "$ca tls.authmode=\"$mode\"" ok
		check_not_present "tls.authmode" "$log"
	done
	run_check warn $mod anon "$ca tls.authmode=\"anon\"" ok
	content_check 'tls.authmode="anon"' "$log"

	run_check late-strict $mod anon "$ca tls.authmode=\"anon\"" ok
	run_check late-strict $mod plain 'tls="off"' ok

	run_check strict $mod plain 'tls="off"' ok
	check_not_present "$no_authmode" "$log"
done

exit_test
