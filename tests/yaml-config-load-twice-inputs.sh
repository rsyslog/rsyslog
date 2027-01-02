#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML counterpart of part 1 of config-load-twice-inputs.sh: a YAML config
# with the reload-capable inputs impstats, imudp, imfile and imptcp (module
# parameters and inputs) loads three more times, detached, with the same
# result, summary and messages as the first load, and each detached load is
# freed again without touching process state. Legacy $ settings have no YAML
# form, so part 2 of that test has no counterpart here.
# Oracle: see config-load-twice-common.sh. No message is processed.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh
require_plugin impstats
require_plugin imudp
require_plugin imfile
require_plugin imptcp

mkdir -p "${RSYSLOG_DYNNAME}.spool"
touch "${RSYSLOG_DYNNAME}.input.a"
cat >"${RSYSLOG_DYNNAME}.yaml" <<YAML_EOF
version: 2
global:
  workDirectory: "${RSYSLOG_DYNNAME}.spool"
modules:
  - load: "../plugins/impstats/.libs/impstats"
    interval: "300"
    format: json
    log.file: "$(pwd)/${RSYSLOG_DYNNAME}.stats.log"
    log.syslog: "off"
  - load: "../plugins/imudp/.libs/imudp"
    batchSize: "16"
  - load: "../plugins/imfile/.libs/imfile"
    mode: polling
    pollingInterval: "5"
  - load: "../plugins/imptcp/.libs/imptcp"
    threads: "2"
inputs:
  - type: imudp
    port: "0"
    ruleset: main
  - type: imfile
    file: "$(pwd)/${RSYSLOG_DYNNAME}.input.a"
    tag: "a:"
    ruleset: main
  - type: imptcp
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.ptcp_port"
    ruleset: main
rulesets:
  - name: main
    script: |
      action(type="omfile" file="${RSYSLOG_OUT_LOG}")
YAML_EOF
load_twice_check "${RSYSLOG_DYNNAME}.yaml"
exit_test
