#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# YAML companion of omfwd-errfile-maxsize.sh: action.errorfile and
# action.errorfile.maxsize set through the YAML frontend. omfwd cannot reach
# its target (invalid network namespace), so every message ends up in the
# error file. Oracle: the file stays within the limit and holds only complete
# JSON records.
. ${srcdir:=.}/diag.sh init
export MAX_ERROR_SIZE=1999
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
call main
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
rulesets:
  - name: main
    filter: "*.*"
    actions:
      - type: omfwd
        target: 1.2.3.4
        port: "1234"
        protocol: tcp
        networknamespace: doesNotExist
        action.errorfile: "${RSYSLOG2_OUT_LOG}"
        action.errorfile.maxsize: "${MAX_ERROR_SIZE}"
YAMLEOF
sed -i -e "s|\${RSYSLOG2_OUT_LOG}|${RSYSLOG2_OUT_LOG}|g" -e "s|\${MAX_ERROR_SIZE}|${MAX_ERROR_SIZE}|g" \
	"${RSYSLOG_DYNNAME}.yaml"
startup
shutdown_when_empty
wait_shutdown
errfile_records_check ${RSYSLOG2_OUT_LOG} ${MAX_ERROR_SIZE}
exit_test
