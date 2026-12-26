#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of oversizemsg-errorfile-sizelimit.sh and
# imtcp-oversizemsg-errorfile-sizelimit.sh: verify that
# oversizemsg.errorfile.rotation.sizelimit works from the YAML frontend, both
# as global setting and as per-input imtcp override.
#
# Setup: global maxMessageSize=230, so every ~450 byte tcpflood message is
# oversize and yields one JSON record (about 850 bytes). Input "glob" uses the
# global error file with the global limit of 2k; input "own" has its own error
# file with a per-input limit of 1k, so each record there replaces the previous.
# 10 messages are sent to each input.
# Oracle: the global file is not larger than 2048 bytes, holds msgnum 9 but not
# msgnum 0; the per-input file is not larger than 1024 bytes and holds only the
# last record (msgnum 9). Without the limit both files would hold 10 records.
# rsyslog's own oversize messages go to the global error file, too. Warnings from
# the config load are not yet cut to maxMessageSize, and the main thread may
# write them after the last test message, which is then discarded. The
# insecure-default warnings for plain TCP are that long, so they are turned off
# with compatibility.defaults.secure.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'

cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
global:
  compatibility.defaults.secure: "backward-compatible"
  maxMessageSize: "230"
  oversizemsg.errorfile: "${RSYSLOG_DYNNAME}.oversize.log"
  oversizemsg.errorfile.rotation.sizelimit: "2k"
  oversizemsg.report: "off"
  oversizemsg.input.mode: "truncate"

modules:
  - load: "../plugins/imtcp/.libs/imtcp"

inputs:
  - type: imtcp
    name: glob
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.port1"
    address: "127.0.0.1"
    ruleset: main
  - type: imtcp
    name: own
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.port2"
    address: "127.0.0.1"
    oversizemsg.errorfile: "${RSYSLOG_DYNNAME}.oversize2.log"
    oversizemsg.errorfile.rotation.sizelimit: "1k"
    ruleset: main

templates:
  - name: outfmt
    type: string
    string: "%inputname%|%msg%\\n"

rulesets:
  - name: main
    script: |
      action(type="omfile" file="${RSYSLOG_OUT_LOG}" template="outfmt")
YAMLEOF

startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.port1"
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.port2"
tcpflood -p$TCPFLOOD_PORT -m10 -d400
tcpflood -p$TCPFLOOD_PORT2 -m10 -d400
shutdown_when_empty
wait_shutdown

size=$(wc -c < $RSYSLOG_DYNNAME.oversize.log)
if [ "$size" -gt 2048 ]; then
	echo "FAIL: global oversize error file has $size bytes, limit is 2048"
	error_exit 1
fi
content_check 'msgnum:00000009:' $RSYSLOG_DYNNAME.oversize.log
check_not_present 'msgnum:00000000:' $RSYSLOG_DYNNAME.oversize.log
check_not_present '"inputname": "own"' $RSYSLOG_DYNNAME.oversize.log
size=$(wc -c < $RSYSLOG_DYNNAME.oversize2.log)
if [ "$size" -gt 1024 ]; then
	echo "FAIL: per-input oversize error file has $size bytes, limit is 1024"
	error_exit 1
fi
nrec=$(wc -l < $RSYSLOG_DYNNAME.oversize2.log)
if [ "$nrec" != "1" ]; then
	echo "FAIL: per-input oversize error file must hold exactly 1 record, has $nrec"
	cat $RSYSLOG_DYNNAME.oversize2.log
	error_exit 1
fi
content_check 'msgnum:00000009:' $RSYSLOG_DYNNAME.oversize2.log
exit_test
