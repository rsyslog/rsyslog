#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# A reverse lookup name with control characters must not become fromhost or
# HOSTNAME. glibc's DNS resolver rejects such names, but /etc/hosts, NSS
# modules and other resolvers return them. The DNS cache treats them like a
# malicious PTR record: the sender's IP is used instead, and the error
# message shows the name with control characters escaped as #ooo.
#
# Setup: an LD_PRELOAD helper makes every reverse lookup return
# "evil<ESC>[31mred<CR>host.example"; numeric lookups stay real.
# Stimulus: NUMMESSAGES UDP messages from 127.0.0.1.
# Oracle: every output line has fromhost 127.0.0.1, the output files contain
# no raw ESC or CR byte, and the internal "Malicious PTR record" message
# names the host as "evil#033[31mred#015host.example".
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_plugin imudp
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"

export RSYSLOG_PRELOAD=".libs/liboverride_getnameinfo_ctrl.so"
export NUMMESSAGES=5
export ERRLOG="$RSYSLOG_DYNNAME.errmsg.log"
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp_port"
      ruleset="udp")

template(name="outfmt" type="string" string="%fromhost%|%hostname%|%msg%\n")
ruleset(name="udp") {
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
if $msg contains "Malicious PTR record" then
	action(type="omfile" file="'$ERRLOG'")
'
startup
assign_file_content UDP_PORT "${RSYSLOG_DYNNAME}.udp_port"

# no HOSTNAME in the messages, so hostname falls back to the resolved name
tcpflood -Tudp -p"$UDP_PORT" -m"$NUMMESSAGES" -M "<13>msgnum:ptr-ctrl"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" "$NUMMESSAGES" 100
shutdown_when_empty
wait_shutdown

count=$(grep -c '^127\.0\.0\.1|127\.0\.0\.1|' "$RSYSLOG_OUT_LOG")
if [ "$count" != "$NUMMESSAGES" ]; then
	echo "FAIL: expected $NUMMESSAGES lines with fromhost and hostname 127.0.0.1, found $count"
	cat -v "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
if LC_ALL=C grep -q "$(printf '[\033\r]')" "$RSYSLOG_OUT_LOG" "$ERRLOG"; then
	echo "FAIL: raw control character in output"
	cat -v "$RSYSLOG_OUT_LOG" "$ERRLOG"
	error_exit 1
fi
if ! grep -q 'HOST = "evil#033\[31mred#015host.example"' "$ERRLOG"; then
	echo "FAIL: no escaped malicious PTR record message"
	cat -v "$ERRLOG"
	error_exit 1
fi
exit_test
