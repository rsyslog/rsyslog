#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of clickhouse-http-timeout-config.sh: the omclickhouse
# insert timeout set through the YAML frontend. No live server and no timing
# waits are needed; the oracle is the effective per-action value logged in
# debug mode at action creation: a default action must report 30000 and an
# action with an explicit timeout of 0 must report 0.
. ${srcdir:=.}/diag.sh init
export RSYSLOG_DEBUG="debug nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.debuglog"
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
modules:
  - load: "../plugins/omclickhouse/.libs/omclickhouse"

rulesets:
  - name: chtimeout
    statements:
      - if: '$msg == "unused"'
        then:
          - type: omclickhouse
            server: "127.0.0.1"
            port: "9"
          - type: omclickhouse
            server: "127.0.0.1"
            port: "9"
            timeout: "0"
YAMLEOF
startup
shutdown_when_empty
wait_shutdown
grep -Eq 'omclickhouse: insert timeout=30000$' "$RSYSLOG_DEBUGLOG" || error_exit 1
grep -Eq 'omclickhouse: insert timeout=0$' "$RSYSLOG_DEBUGLOG" || error_exit 1
exit_test
