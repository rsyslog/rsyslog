#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that preserveFQDN templates follow local host name changes across
# HUP, including a return to a name seen before (the reused-name path).
# gethostname() is replaced via LD_PRELOAD so the test can change the lookup
# result without touching the system hostname. Oracle: after each HUP the
# test injects 10 messages and waits for the queue to drain, so every group
# of 10 output lines must carry exactly the name set before that HUP; the
# output is compared byte for byte with the expected sequence.
# PRESERVEFQDN_HUP_YAML=1 sets preserveFQDN through the YAML frontend
# (used by yaml-preservefqdn-hup.sh).
. ${srcdir:=.}/diag.sh init
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
export RSYSLOG_PRELOAD=.libs/liboverride_gethostname.so
export RSYSLOG_TEST_HOSTNAME_FILE="$RSYSLOG_DYNNAME.hostname"
printf %s one.example > "$RSYSLOG_TEST_HOSTNAME_FILE"
generate_conf
if [ "${PRESERVEFQDN_HUP_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
global:
  preserveFQDN: "on"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
global(preserveFQDN="on")
'
fi
add_conf '
template(name="outfmt" type="string" string="%$myhostname%\n")
if $msg contains "msgnum:" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
for host in one.example two.test two.test one.example; do
    printf %s "$host" > "$RSYSLOG_TEST_HOSTNAME_FILE"
    issue_HUP
    injectmsg 0 10
    wait_queueempty
    for ((i=0;i<10;i++)); do echo "$host"; done >> "$RSYSLOG_DYNNAME.expected"
done
shutdown_when_empty
wait_shutdown
diff -u "$RSYSLOG_DYNNAME.expected" "$RSYSLOG_OUT_LOG" || error_exit 1
exit_test
