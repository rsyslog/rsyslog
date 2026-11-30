#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of imudp-ipfreebind.sh: the imudp "ipfreebind" input
# parameter must be accepted by the YAML frontend and take effect.
# 192.0.2.1 (TEST-NET-1, RFC 5737) is never a local address, so only the
# IP_FREEBIND retry can bind it. Oracle: the warning
# "bound address 192.0.2.1 IP free" appears in the testbench
# internal-message file ($RSYSLOG_DYNNAME.started); wait_content polls
# for it (the warning travels through the main queue, so it can arrive
# after startup returns) and shutdown only starts afterwards.
# Skipped where IP_FREEBIND does not exist (non-Linux systems).
. ${srcdir:=.}/diag.sh init
require_plugin imudp
require_yaml_support
if [ "$(uname)" != "Linux" ]; then
	echo "IP_FREEBIND is Linux-specific - skipping test"
	exit 77
fi
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
cat >"${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imudp/.libs/imudp"

inputs:
  - type: imudp
    address: "192.0.2.1"
    port: "0"
    ipfreebind: "2"
YAMLEOF
startup
wait_content "bound address 192\\.0\\.2\\.1 IP free" "$RSYSLOG_DYNNAME.started"
shutdown_immediate
wait_shutdown
exit_test
