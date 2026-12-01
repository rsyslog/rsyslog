#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# YAML companion of action-writeallmark-off.sh: action.writeallmarkmessages
# set through the YAML frontend. immark emits a mark every 4 seconds while
# regular messages arrive every 200 ms for 10 seconds, so every mark falls
# into busy traffic (time_t has one-second granularity; the 2-second quiet
# period leaves enough margin). Oracle: the "on" action receives marks, the
# "off" action receives none.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=50
export IMDIAG_INJECTMSG_DELAY_MS=200
generate_conf
add_conf '
module(load="../plugins/immark/.libs/immark" interval="4")
include(file="'${RSYSLOG_DYNNAME}'.yaml")
call main
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: string
    string: "%msg%\n"

rulesets:
  - name: main
    filter: "*.*"
    actions:
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
        template: outfmt
        action.writeallmarkmessages: "on"
      - type: omfile
        file: "${RSYSLOG2_OUT_LOG}"
        template: outfmt
        action.writeallmarkmessages: "off"
YAMLEOF
sed -i -e "s|\${RSYSLOG_OUT_LOG}|${RSYSLOG_OUT_LOG}|g" -e "s|\${RSYSLOG2_OUT_LOG}|${RSYSLOG2_OUT_LOG}|g" \
	"${RSYSLOG_DYNNAME}.yaml"
startup
injectmsg
shutdown_when_empty
wait_shutdown
content_check "-- MARK --" "$RSYSLOG_OUT_LOG"
content_check "msgnum:" "$RSYSLOG2_OUT_LOG" # the "off" action did receive regular traffic
if grep -q -- "-- MARK --" "$RSYSLOG2_OUT_LOG"; then
	echo "FAIL: mark message written although the action had traffic"
	grep -n -- "-- MARK --" "$RSYSLOG2_OUT_LOG"
	error_exit 1
fi
exit_test
