#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that omfwd stays inside the configured networkNamespace when a TCP
# send fails in the middle of a batch and tcpclt reconnects on its own.
#
# Two receivers listen on the same 127.0.0.1 port: one inside the namespace,
# which is the configured destination and drops its first connection after
# the first message, and one in rsyslogd's own namespace. A one-byte send
# buffer makes omfwd write to the socket for every message, so the send error
# is seen inside the next batch; extendedConnectionCheck is off so that it is
# not seen before the batch starts.
#
# OMFWD_NETNS_YAML=1 configures the omfwd action through the YAML frontend
# (used by yaml-omfwd-netns-tcp-reconnect.sh).
#
# PASS: the receiver outside the namespace gets no data and the last message
# arrives inside the namespace. FAIL: any data arrives outside the namespace.
echo ===============================================================================
echo \[omfwd-netns-tcp-reconnect.sh\]: omfwd TCP reconnect must stay in networkNamespace
echo This test must be run with CAP_SYS_ADMIN capabilities [network namespace creation/change required]
if [ "$EUID" -ne 0 ]; then
    exit 77 # Not root, skip this test
fi

. ${srcdir:=.}/diag.sh init
require_netns_capable
generate_conf
export NUMMESSAGES=101

NS="$(basename ${RSYSLOG_DYNNAME}).rsyslog_ns"
OUTSIDE_LOG="${RSYSLOG_DYNNAME}.outside.log"

test_error_exit_handler() {
    ip netns delete "${NS}" > /dev/null 2>&1
}

ip netns add "${NS}"
ip netns exec "${NS}" ip link set dev lo up

# The receiver in rsyslogd's own namespace picks the port. The namespace is
# new, so the same port is free inside it.
start_minitcpsrvr "${OUTSIDE_LOG}" 1
ip netns exec "${NS}" ./minitcpsrv -t127.0.0.1 -p "${MINITCPSRVR_PORT1}" -f "${RSYSLOG_OUT_LOG}" \
    -L "${RSYSLOG_DYNNAME}.inside.ready" -D1 -B1 &
MINITCPSRVR_PIDS="${MINITCPSRVR_PIDS:-} $!"
wait_file_exists "${RSYSLOG_DYNNAME}.inside.ready"

add_conf '
# the second injection must be processed in batches of several messages
main_queue(queue.timeoutShutdown="10000"
	queue.minDequeueBatchSize="20" queue.minDequeueBatchSize.timeout="2000")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
module(load="builtin:omfwd" template="outfmt" iobuffer.maxSize="1")
'
if [ "${OMFWD_NETNS_YAML:-0}" = "1" ]; then
    cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
rulesets:
  - name: fwd
    actions:
      - type: omfwd
        target: "127.0.0.1"
        port: "${MINITCPSRVR_PORT1}"
        protocol: tcp
        networkNamespace: "${NS}"
        extendedConnectionCheck: "off"
        action.resumeRetryCount: "-1"
        action.resumeInterval: "1"
YAMLEOF
    add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call fwd
'
else
    add_conf '
if $msg contains "msgnum:" then {
	action(type="omfwd" target="127.0.0.1" port="'${MINITCPSRVR_PORT1}'" protocol="tcp"
		networkNamespace="'${NS}'"
		extendedConnectionCheck="off"
		action.resumeRetryCount="-1" action.resumeInterval="1")
}
'
fi
startup

# first message: received inside the namespace, which then drops the connection
injectmsg 0 1
wait_file_lines "${RSYSLOG_OUT_LOG}" 1

# the first write to the dropped connection still succeeds, a later one fails
# inside the batch and makes tcpclt reconnect
injectmsg 1 $((NUMMESSAGES - 1))
shutdown_when_empty
wait_shutdown

ip netns delete "${NS}"

if [ -s "${OUTSIDE_LOG}" ]; then
    echo "FAIL: omfwd sent data to a receiver outside of network namespace ${NS}:"
    cat "${OUTSIDE_LOG}"
    error_exit 1
fi
# the write that hit the dropped connection is lost, so no sequence check
content_check "$(printf '%08d' $((NUMMESSAGES - 1)))"
exit_test
