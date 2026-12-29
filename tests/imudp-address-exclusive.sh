#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# imudp address.exclusive: a helper holds a loopback UDP port with
# SO_REUSEADDR set. By default imudp also sets SO_REUSEADDR, so it may share
# that port: with inputStartupPolicy=require-all rsyslogd must keep running
# and must not report a bind failure. With address.exclusive="on" imudp binds
# without SO_REUSEADDR, so the bind must fail and require-all must abort
# startup with the bind diagnostic.
# Oracle: process exit status within a bound (124 = still running after 3 s,
# i.e. started fine; a prompt non-zero exit within 10 s = startup aborted)
# plus the "Could not create udp listener" diagnostic in the process output.
# The port file proves that the holder is listening before rsyslogd starts.
# IMUDP_EXCLUSIVE_YAML=1 (yaml-imudp-address-exclusive.sh) writes the same
# configuration in YAML.
. ${srcdir:=.}/diag.sh init
require_plugin imudp
check_command_available python3

root=$(cd .. && pwd)
testdir=$PWD
daemon="$root/tools/rsyslogd"
modules="$root/plugins/imudp/.libs:$root/plugins/omfile/.libs:$root/runtime/.libs"
portfile="$testdir/$RSYSLOG_DYNNAME.holder.port"
holder_log="$testdir/$RSYSLOG_DYNNAME.holder.log"

python3 -u -c '
import signal
import socket
import sys

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
sock.bind(("127.0.0.1", 0))
with open(sys.argv[1], "w") as port_file:
    port_file.write(str(sock.getsockname()[1]))
while True:
    signal.pause()
' "$portfile" > "$holder_log" 2>&1 &
holder_pid=$!
cleanup_holder() {
	kill "$holder_pid" 2>/dev/null || :
	wait "$holder_pid" 2>/dev/null || :
}
trap cleanup_holder EXIT

# Portable bound (no GNU timeout on macOS). Returns 124 when rsyslogd is
# still running at the deadline, after stopping it.
run_bounded() {
	local seconds=$1 config=$2 log=$3 pid elapsed
	"$daemon" -n -iNONE -f "$config" -M "$modules" > "$log" 2>&1 &
	pid=$!
	for ((elapsed = 0; elapsed < seconds; elapsed++)); do
		if ! kill -0 "$pid" 2>/dev/null; then
			wait "$pid"
			return $?
		fi
		sleep 1
	done
	kill "$pid" 2>/dev/null || :
	for ((elapsed = 0; elapsed < 2; elapsed++)); do
		kill -0 "$pid" 2>/dev/null || break
		sleep 1
	done
	kill -KILL "$pid" 2>/dev/null || :
	wait "$pid" 2>/dev/null || :
	return 124
}

wait_file_exists_for_process "$portfile" "$holder_pid" 10 "imudp holder" "$holder_log"
port=$(cat "$portfile")
case "$port" in
	''|*[!0-9]*) error_exit 1 "invalid holder port: $port" ;;
esac

# $2 is the value of address.exclusive, or empty for the default
write_conf() {
	local exclusive=
	[ -z "$2" ] || exclusive="address.exclusive=\"$2\""
	if [ "${IMUDP_EXCLUSIVE_YAML:-0}" = 1 ]; then
		cat > "$1" <<EOF
global:
  inputStartupPolicy: "require-all"
modules:
  - load: "imudp"
inputs:
  - type: imudp
    address: "127.0.0.1"
    port: "$port"
${2:+    address.exclusive: "$2"}
    ruleset: out
rulesets:
  - name: out
    actions:
      - type: omfile
        file: "$testdir/$RSYSLOG_DYNNAME.out"
EOF
	else
		cat > "$1" <<EOF
global(inputStartupPolicy="require-all")
module(load="imudp")
input(type="imudp" address="127.0.0.1" port="$port" $exclusive)
action(type="omfile" file="$testdir/$RSYSLOG_DYNNAME.out")
EOF
	fi
}
conf_suffix=conf
if [ "${IMUDP_EXCLUSIVE_YAML:-0}" = 1 ]; then
	require_yaml_support
	conf_suffix=yaml
fi

# default: shared address, the bind must succeed
config="$testdir/$RSYSLOG_DYNNAME.shared.$conf_suffix"
log="$testdir/$RSYSLOG_DYNNAME.shared.log"
write_conf "$config" ""
run_bounded 3 "$config" "$log"
status=$?
if [ "$status" -ne 124 ]; then
	cat "$log"
	error_exit 1 "default (shared) listener did not start (status $status)"
fi
if grep -Fq 'Could not create udp listener' "$log"; then
	cat "$log"
	error_exit 1 "default (shared) listener reported a bind failure"
fi

# address.exclusive="on": the bind must fail and abort strict startup
config="$testdir/$RSYSLOG_DYNNAME.exclusive.$conf_suffix"
log="$testdir/$RSYSLOG_DYNNAME.exclusive.log"
write_conf "$config" "on"
run_bounded 10 "$config" "$log"
status=$?
if [ "$status" -eq 0 ] || [ "$status" -ge 124 ]; then
	cat "$log"
	error_exit 1 "exclusive listener shared the port (status $status)"
fi
grep -Fq 'Could not create udp listener' "$log" || { cat "$log"; error_exit 1 "exclusive: missing bind diagnostic"; }

exit_test
