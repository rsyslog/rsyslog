#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: imuxsock must not overwrite the
# severity of a shared, named ratelimit() policy with its own socket
# default (severity 1). Two phases, one per call site:
# - phase 1: an additional socket with ratelimit.name (addListner())
# - phase 2: the system socket, renamed via SysSock.Name, with
#   syssock.ratelimit.name (activateListeners())
# The named policy applies only from notice down. Two notices exhaust its
# budget. Errors must still pass, so an error marker sent last must appear.
# Phase 1 also sets ratelimit.severity next to ratelimit.name: that value
# is ignored and must be reported with a warning.
# Oracle: the marker arrives (wait_content) and exactly 2 notices and 2
# errors are logged. Before the fix the policy was rewritten to severity 1,
# errors were limited as well and the marker never arrived.
# With USE_YAML=YES the policy, the module and the input are read from a YAML
# file (yaml-imuxsock_ratelimit_name.sh).
. ${srcdir:=.}/diag.sh init
if [ "$USE_YAML" = "YES" ]; then
	require_yaml_support
fi

send_burst() {
	$PYTHON - "$1" <<'PYTHON' || error_exit 1
import socket
import sys
with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
    sock.connect(sys.argv[1])
    for priority, text in [(13, "notice-1"), (13, "notice-2"), (13, "notice-3"), (11, "urgent-1"), (11, "urgent-end")]:
        sock.send(f"<{priority}>Oct 11 22:14:15 test: {text}".encode())
PYTHON
}

# phase 1: additional socket
generate_conf
if [ "$USE_YAML" = "YES" ]; then
	cat > "$RSYSLOG_DYNNAME.input.yaml" <<YAML
ratelimits:
  - name: imuxsock_test_limit
    interval: 60
    burst: 2
    severity: notice
modules:
  - load: "../plugins/imuxsock/.libs/imuxsock"
    SysSock.Use: "off"
inputs:
  - type: imuxsock
    Socket: "$RSYSLOG_DYNNAME-imuxsock.sock"
    ratelimit.name: imuxsock_test_limit
    ratelimit.severity: "7"
YAML
	add_conf 'include(file="'$RSYSLOG_DYNNAME'.input.yaml")
'
else
	add_conf '
ratelimit(name="imuxsock_test_limit" interval="60" burst="2" severity="notice")

module(load="../plugins/imuxsock/.libs/imuxsock"
       SysSock.Use="off")
input(type="imuxsock" Socket="'$RSYSLOG_DYNNAME'-imuxsock.sock"
      ratelimit.name="imuxsock_test_limit" ratelimit.severity="7")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg%\n")
if $inputname == "imuxsock" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
send_burst "$RSYSLOG_DYNNAME-imuxsock.sock"
wait_content "urgent-end" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
content_check_with_count "notice-" 2
content_check_with_count "urgent-" 2
# ratelimit.severity next to ratelimit.name is ignored with a warning
content_check "ratelimit.severity is ignored" "$RSYSLOG_DYNNAME.started"

# phase 2: system socket (same output file, emptied first)
rm -f "$RSYSLOG_OUT_LOG"
generate_conf 2
if [ "$USE_YAML" = "YES" ]; then
	cat > "$RSYSLOG_DYNNAME.input.yaml" <<YAML
ratelimits:
  - name: imuxsock_syssock_limit
    interval: 60
    burst: 2
    severity: notice
modules:
  - load: "../plugins/imuxsock/.libs/imuxsock"
    SysSock.Name: "$RSYSLOG_DYNNAME-sys.sock"
    SysSock.RateLimit.Name: imuxsock_syssock_limit
YAML
	add_conf 'include(file="'$RSYSLOG_DYNNAME'.input.yaml")
' 2
else
	add_conf '
ratelimit(name="imuxsock_syssock_limit" interval="60" burst="2" severity="notice")

module(load="../plugins/imuxsock/.libs/imuxsock"
       SysSock.Name="'$RSYSLOG_DYNNAME'-sys.sock"
       SysSock.RateLimit.Name="imuxsock_syssock_limit")
' 2
fi
add_conf '
template(name="outfmt" type="string" string="%msg%\n")
if $inputname == "imuxsock" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
' 2
startup 2
send_burst "$RSYSLOG_DYNNAME-sys.sock"
wait_content "urgent-end" "$RSYSLOG_OUT_LOG"
shutdown_when_empty 2
wait_shutdown 2
content_check_with_count "notice-" 2
content_check_with_count "urgent-" 2
exit_test
