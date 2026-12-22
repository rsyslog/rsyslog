#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: when a DTLS peer closes its session cleanly (close_notify) and one
# more datagram for that session arrives afterwards, imdtls must release the
# session instead of polling the readable socket again and again.
# Setup: anon imdtls listener with a 60 s session timeout; tcpflood sends one
# message over DTLS through a relay that injects one non-DTLS datagram right
# after the client's close_notify alert.
# Oracle: the message is delivered, the relay saw the close_notify, and in the
# following 3 s rsyslogd uses less than half a CPU core in total (before the
# fix the imdtls thread used a full core until the session timeout). The 1 s
# settle wait lets the relay forward the trailing datagram first.
# yaml-imdtls-close-notify-trailing.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
check_command_available python3
if [ ! -r /proc/self/stat ]; then
	echo "SKIP: the CPU measurement needs a Linux-style /proc/<pid>/stat"
	exit 77
fi
export NUMMESSAGES=1
export PORT_RCVR_FILE="$RSYSLOG_DYNNAME.rcvr_port"
generate_conf
add_conf '
global( defaultNetstreamDriverCAFile="'$srcdir'/tls-certs/ca.pem"
	defaultNetstreamDriverCertFile="'$srcdir'/tls-certs/cert.pem"
	defaultNetstreamDriverKeyFile="'$srcdir'/tls-certs/key.pem")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imdtls/.libs/imdtls"
    tls.AuthMode: anon

inputs:
  - type: imdtls
    port: "0"
    listenPortFileName: "$PORT_RCVR_FILE"
    timeout: "60"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../plugins/imdtls/.libs/imdtls" tls.AuthMode="anon")
input(type="imdtls" port="0" listenPortFileName="'$PORT_RCVR_FILE'" timeout="60")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"
python3 "$srcdir/imdtls-close-notify-trailing-proxy.py" "$PORT_RCVR" 30 > "$RSYSLOG_DYNNAME.proxy.log" &
proxy_pid=$!
for _ in $(seq 1 50); do
	grep -q '^PORT ' "$RSYSLOG_DYNNAME.proxy.log" && break
	./msleep 100
done
PROXY_PORT=$(awk '/^PORT /{print $2}' "$RSYSLOG_DYNNAME.proxy.log")
if [ -z "$PROXY_PORT" ]; then
	kill $proxy_pid
	error_exit 1 "relay did not start"
fi
tcpflood -Tdtls -b1 -W1000 -L0 -p"$PROXY_PORT" -m1 -x"$srcdir/tls-certs/ca.pem" \
	-Z"$srcdir/tls-certs/cert.pem" -z"$srcdir/tls-certs/key.pem"
wait_file_lines "$RSYSLOG_OUT_LOG" 1
./msleep 1000
if ! grep -q 'TRAILING SENT' "$RSYSLOG_DYNNAME.proxy.log"; then
	kill $proxy_pid
	error_exit 1 "relay did not see the client close_notify"
fi
pid=$(cat "$RSYSLOG_PIDBASE.pid")
ticks() { awk '{print $14 + $15}' "/proc/$pid/stat"; }
start=$(ticks)
./msleep 3000
end=$(ticks)
case "$start:$end" in
	*[!0-9:]* | :* | *:)
		kill $proxy_pid 2>/dev/null
		error_exit 1 "could not measure the CPU time of rsyslogd (samples '$start', '$end')";;
esac
used=$(( end - start ))
hz=$(getconf CLK_TCK)
echo "rsyslogd CPU ticks in 3 s: $used (CLK_TCK $hz)"
kill $proxy_pid 2>/dev/null
shutdown_when_empty
wait_shutdown
if [ "$used" -ge $(( hz * 3 / 2 )) ]; then
	error_exit 1 "imdtls kept busy after close_notify: $used ticks in 3 s"
fi
export EXPECTED='00000000'
cmp_exact
exit_test
