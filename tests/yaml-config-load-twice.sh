#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Loading the same YAML config twice in one process must give two equal
# configs (repeatable config load, milestone M2 of the config reload work).
# YAML counterpart of config-load-twice.sh: global settings, a built-in
# module with parameters, a dynamically loaded module (imtcp) with
# parameters and an input, templates, rulesets, and an inline RainerScript
# block. Oracle: see config-load-twice-common.sh. No message is processed.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh

mkdir -p "${RSYSLOG_DYNNAME}.spool"
cat >"${RSYSLOG_DYNNAME}.yaml" <<YAML_EOF
version: 2
global:
  workDirectory: "${RSYSLOG_DYNNAME}.spool"
  maxMessageSize: 8k
modules:
  - load: "builtin:omfile"
    template: "RSYSLOG_FileFormat"
  - load: "../plugins/imtcp/.libs/imtcp"
    maxSessions: "100"
inputs:
  - type: imtcp
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.tcpflood_port"
    ruleset: main
templates:
  - name: yt
    type: string
    string: "%msg%\\n"
rulesets:
  - name: main
    script: |
      if \$msg contains "a" then {
        action(type="omfile" file="${RSYSLOG_DYNNAME}.a.log" template="yt")
      }
      call second
  - name: second
    script: |
      action(type="omfile" file="${RSYSLOG_OUT_LOG}")
YAML_EOF
load_twice_check "${RSYSLOG_DYNNAME}.yaml"
exit_test
