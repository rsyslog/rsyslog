#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# The YAML frontend passes the pmrelayed prefix parameter and the ruleset
# parser chain: a message with the prefix and the header gets the relayed
# address and loses both, and a message without the prefix is passed on
# unchanged.
# Oracle: exact output after synchronized shutdown. tcpflood sends both
# messages on one connection, so their order is fixed.
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
require_plugin pmrelayed ../contrib/pmrelayed
generate_conf --yaml-only
add_yaml_conf 'modules:'
add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
add_yaml_conf '  - load: "../contrib/pmrelayed/.libs/pmrelayed"'
add_yaml_conf 'parsers:'
add_yaml_conf '  - name: relayed.prefix'
add_yaml_conf '    type: pmrelayed'
add_yaml_conf '    prefix: "RLY1 "'
add_yaml_conf 'templates:'
add_yaml_conf '  - name: outfmt'
add_yaml_conf '    type: string'
add_yaml_conf '    string: "%fromhost-ip%|%rawmsg%\n"'
add_yaml_conf 'inputs:'
add_yaml_conf '  - type: imtcp'
add_yaml_conf '    port: "0"'
add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.tcpflood_port\""
add_yaml_conf '    ruleset: relay'
add_yaml_conf 'rulesets:'
add_yaml_conf '  - name: relay'
add_yaml_conf '    parser: ["relayed.prefix", "rsyslog.rfc3164"]'
add_yaml_conf '    statements:'
add_yaml_conf '      - type: omfile'
add_yaml_conf "        file: \"${RSYSLOG_OUT_LOG}\""
add_yaml_conf '        template: outfmt'
cat > "$RSYSLOG_DYNNAME.input" <<'INPUT'
RLY1 {"fromhost-ip":"192.0.2.1"}<13>Feb  5 01:02:03 host1 tag1: with prefix
{"fromhost-ip":"192.0.2.2"}<13>Feb  5 01:02:03 host2 tag2: without prefix
INPUT
startup
tcpflood -I "$RSYSLOG_DYNNAME.input"
wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
export EXPECTED='192.0.2.1|<13>Feb  5 01:02:03 host1 tag1: with prefix
127.0.0.1|{"fromhost-ip":"192.0.2.2"}<13>Feb  5 01:02:03 host2 tag2: without prefix'
cmp_exact
exit_test
