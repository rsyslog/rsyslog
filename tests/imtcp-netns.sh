#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that imtcp receives traffic in its default namespace and in explicitly
# selected namespaces, including the daemon's own namespace. Listeners with a
# missing namespace must log a listener creation failure. The test waits for
# each received record before sending the next so the exact output proves both
# delivery and ordering across listeners.
echo ===============================================================================
echo \[imtcp-netns.sh\]: test for listening in another network namespace
echo This test must be run with CAP_SYS_ADMIN capabilities [network namespace creation/change required]
if [ "$EUID" -ne 0 ]; then
    exit 77 # Not root, skip this test
fi

. ${srcdir:=.}/diag.sh init
require_netns_capable
check_command_available nsenter
generate_conf

NS_PREFIX=$(basename ${RSYSLOG_DYNNAME})
NS_DEFAULT="${NS_PREFIX}.rsyslog_ns_default"
NS_FAIL=(
   "${NS_PREFIX}.rsyslog_ns_a_fail"
   "${NS_PREFIX}.rsyslog_ns_b_fail"
)
NS_GOOD=(
   "${NS_PREFIX}.rsyslog_ns_c"
   "${NS_PREFIX}.rsyslog_ns_d"
)

add_conf '
$MainMsgQueueTimeoutShutdown 10000
module(
    load="../plugins/imtcp/.libs/imtcp"
    NetworkNamespace="'${NS_DEFAULT}'"
)
input(
    Type="imtcp"
    Port="0"
    Address="127.0.0.1"
    ListenPortFileName="'${NS_DEFAULT}'.port"
)
'

for ns in "${NS_GOOD[@]}" "${NS_FAIL[@]}"; do
    add_conf '
        input(
            Type="imtcp"
            Port="0"
            Address="127.0.0.1"
            NetworkNamespace="'${ns}'"
            ListenPortFileName="'${ns}'.port"
        )
    '
done

add_conf '
input(
    Type="imtcp"
    Port="0"
    Address="127.0.0.1"
    NetworkNamespace=""
    ListenPortFileName="'$RSYSLOG_DYNNAME'.port"
)

template(name="outfmt" type="string" string="%msg:%\n")
:msg, contains, "imtcp-netns:" action(
    type="omfile"
    file="'${RSYSLOG_OUT_LOG}'"
    template="outfmt"
)
'
#
# create network namespace and bring it up
NS=(
    "${NS_DEFAULT}"
    "${NS_GOOD[@]}"
)
cleanup_namespaces() {
    local ns
    for ns in "${NS[@]}"; do
        ip netns delete "${ns}" >/dev/null 2>&1 || :
    done
}
trap cleanup_namespaces EXIT

for ns in "${NS[@]}"; do
    ip netns add "${ns}" || error_exit 1
    nsenter --net="/var/run/netns/${ns}" -- ip link set dev lo up || error_exit 1
done
for ns in "${NS_FAIL[@]}"; do
    ip netns delete "${ns}" > /dev/null 2>&1
done

# now do the usual run
startup
wait_file_exists "${RSYSLOG_DYNNAME}.port"
for ns in "${NS[@]}"; do
    wait_file_exists "${ns}.port"
done

MSGS=()
function logmsg() {
    local ns=$1
    local msg=$2
    local logger_cmd=()
    local port_file=${RSYSLOG_DYNNAME}.port

    if [[ -n "${ns}" ]]; then
        logger_cmd+=(nsenter --net="/var/run/netns/${ns}" --)
        port_file="${ns}.port"
    fi
    logger_cmd+=(
        logger
        --tcp
        --server 127.0.0.1
        --octet-count
        --tag "$0"
        --port "$(cat ${port_file})"
        --
        "imtcp-netns: ${msg}"
    )
    "${logger_cmd[@]}" || error_exit 1
    MSGS+=("imtcp-netns: ${msg}")
    wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" "${#MSGS[@]}"
}

# Inject a few messages
logmsg "" "start message from local namespace"
for ns in "${NS[@]}"; do
    logmsg "${ns}" "test message from namespace ${ns}"
done
logmsg "" "end message from local namespace"

shutdown_when_empty
wait_shutdown

EXPECTED=$(printf '%s\n' "${MSGS[@]}") cmp_exact

for ns in "${NS_FAIL[@]}"; do
    content_check "Could not create tcp listener for port 0 bind-address 127.0.0.1 namespace ${ns}." \
        "${RSYSLOG_DYNNAME}.started"
done
exit_test
