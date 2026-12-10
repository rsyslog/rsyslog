#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2013-12-10 by Rgerhards
# Verify RELP forwarding with TLS and a custom priority string. The receiver
# binds an ephemeral IPv4 listener and the testbench discovers that bound port
# after startup, avoiding the get_free_port race before the sender connects.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
echo testing sending and receiving via relp with TLS enabled and priority string set
relp_config_mode=${1:-}
if [ "$relp_config_mode" = --yaml ]; then require_yaml_support; fi

# Preserve the original fixture for older librelp without the selector.
# Its backend is fixed at build time and is not exposed by the public API.
relp_module_tlslib=
relp_tlslib=
relp_priority='NORMAL:+ANON-DH'
./have_relpEngineSetTLSLibByName
probe_status=$?
case "$probe_status" in
0)
	relp_tlslib=$(./have_relpEngineSetTLSLibByName --preferred-backend) || {
		echo "Could not select a librelp TLS backend for the priority test"
		error_exit 1
	}
	relp_module_tlslib=" tls.tlslib=\"$relp_tlslib\""
	if [ "$relp_tlslib" = openssl ]; then
		# Match librelp's security level for this anonymous TLS test.
		relp_priority='AECDH-AES256-SHA@SECLEVEL=0'
	fi
	;;
1)
	# New YAML parity coverage exercises the explicit backend selector.
	if [ "$relp_config_mode" = --yaml ]; then
		echo "librelp backend selector unavailable; skipping YAML parity test"
		skip_test
	fi
	;;
*) error_exit 1 ;;
esac
echo "RELP TLS backend: ${relp_tlslib:-legacy default}"

write_yaml_config() {
	local fixture=$1
	shift
	local file="$RSYSLOG_DYNNAME.$fixture"
	local tlslib=
	if [ -n "$relp_tlslib" ]; then
		tlslib="    tls.tlslib: \"$relp_tlslib\""
	fi
	sed -e "s|^# @TLSLIB@$|$tlslib|" \
		-e "s|@PRIORITY@|$relp_priority|" \
		-e "s|@PORT@|${PORT_RCVR:-}|" \
		-e "s|@OUTPUT@|$RSYSLOG_OUT_LOG|" \
		"$srcdir/testsuites/$fixture" >"$file" || error_exit 1
	generate_conf "$@"
	add_conf 'include(file="'"$file"'")' "$@"
}

# uncomment for debugging support:
# start up the instances
#export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.receiver.debuglog"
if [ "$relp_config_mode" = --yaml ]; then
	write_yaml_config sndrcv-relp-tls-prio-receiver.yaml
else
	generate_conf
	add_conf '
module(load="../plugins/imrelp/.libs/imrelp"'"$relp_module_tlslib"')
# then SENDER sends to this port (not tcpflood!)
input(type="imrelp" address="127.0.0.1" port="0" tls="on" tls.prioritystring="'"$relp_priority"'")

$template outfmt,"%msg:F,58:2%\n"
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
fi
startup
assign_single_tcp_listener_port PORT_RCVR
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.sender.debuglog"
#valgrind="valgrind"
if [ "$relp_config_mode" = --yaml ]; then
	write_yaml_config sndrcv-relp-tls-prio-sender.yaml 2
	# imdiag injects into the default ruleset. Route those messages to
	# the RELP action declared in the YAML ruleset.
	add_conf 'call relp_send' 2
else
	generate_conf 2
	add_conf '
module(load="../plugins/omrelp/.libs/omrelp"'"$relp_module_tlslib"')

action(type="omrelp" target="127.0.0.1" port="'$PORT_RCVR'" tls="on" tls.prioritystring="'"$relp_priority"'")
' 2
fi
startup 2

# now inject the messages into instance 2. It will connect to instance 1,
# and that instance will record the data.
injectmsg2 1 50000

# shut down sender
shutdown_when_empty 2
wait_shutdown 2
# now it is time to stop the receiver as well
shutdown_when_empty
wait_shutdown

seq_check 1 50000
exit_test
