#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of omudpspoof-mtu-range.sh: the omudpspoof "mtu" range
# check must also apply when the actions come from a YAML config.
# Oracle: mtu 67 and 65536 are rejected at config load with the range
# error, the boundary values 68 and 65535 load without it (exactly two
# error lines). No packets are sent, so root is not needed.
# This file is part of the rsyslog project, released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
include(file="'"${RSYSLOG_DYNNAME}"'.yaml")
'
cp -f "$srcdir/testsuites/yaml-omudpspoof-mtu-range.yaml" "${RSYSLOG_DYNNAME}.yaml"
startup
shutdown_when_empty
wait_shutdown
content_check "omudpspoof: mtu 67 is outside the valid range 68..65535"
content_check "omudpspoof: mtu 65536 is outside the valid range 68..65535"
content_count_check "is outside the valid range" 2
exit_test
