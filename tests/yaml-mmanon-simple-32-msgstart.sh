#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# YAML companion of mmanon_simple_32_ipv4_msgstart.sh: the YAML frontend
# passes ipv4.mode="simple", ipv4.bits="32" and ipv4.replacechar to mmanon,
# and an address at the very start of the message text is masked without
# the octet walk leaving the message copy.
# Oracle: the exact output below, and on sanitizer builds the absence of a
# heap-buffer-overflow report (before the fix the walk read one byte before
# the buffer for every such message).
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_plugin mmanon
require_yaml_support

generate_conf --yaml-only
add_yaml_conf 'modules:'
add_yaml_conf '  - load: "../plugins/mmanon/.libs/mmanon"'
add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
add_yaml_conf 'inputs:'
add_yaml_conf '  - type: imtcp'
add_yaml_conf '    address: "127.0.0.1"'
add_yaml_conf '    port: "0"'
add_yaml_conf '    listenPortFileName: "'${RSYSLOG_DYNNAME}'.tcpflood_port"'
add_yaml_conf '    ruleset: main'
add_yaml_conf 'templates:'
add_yaml_conf '  - name: outfmt'
add_yaml_conf '    type: string'
add_yaml_conf '    string: "%msg%\n"'
add_yaml_conf 'rulesets:'
add_yaml_conf '  - name: main'
add_yaml_conf '    actions:'
add_yaml_conf '      - type: mmanon'
add_yaml_conf '        ipv4.bits: "32"'
add_yaml_conf '        ipv4.mode: "simple"'
add_yaml_conf '        ipv4.replacechar: "*"'
add_yaml_conf '      - type: omfile'
add_yaml_conf '        file: "'${RSYSLOG_OUT_LOG}'"'
add_yaml_conf '        template: outfmt'

startup
tcpflood -m1 -M "\"<129>Mar 10 01:00:00 172.20.245.8 tag:1.2.3.4
<129>Mar 10 01:00:00 172.20.245.8 tag:172.0.234.255 after
<129>Mar 10 01:00:00 172.20.245.8 tag:9.8.7.6\""

shutdown_when_empty
wait_shutdown
export EXPECTED='*.*.*.*
***.*.***.*** after
*.*.*.*'
cmp_exact

exit_test
