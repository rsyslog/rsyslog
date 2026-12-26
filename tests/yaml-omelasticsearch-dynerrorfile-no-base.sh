#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# YAML companion for omelasticsearch dynErrorFile. The YAML action sets
# dynErrorFile, dynErrorFileCacheSize and an errorFile template without a
# fixed leading directory. Configuration validation must fail with the
# dynErrorFile base-directory diagnostic, which proves that the YAML frontend
# delivers the new parameters and that templates whose rendered name cannot be
# confined to a directory are rejected. rsyslogd -N1 stderr is the oracle
# because the action is rejected while the configuration is being loaded.
. ${srcdir:=.}/diag.sh init
require_plugin omelasticsearch

generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'

cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
modules:
  - load: "../plugins/omelasticsearch/.libs/omelasticsearch"

templates:
  - name: errfile
    type: string
    string: "%hostname%.err"

rulesets:
  - name: main
    actions:
      - type: omelasticsearch
        server: "127.0.0.1"
        bulkmode: "on"
        errorFile: errfile
        dynErrorFile: "on"
        dynErrorFileCacheSize: "5"
YAMLEOF

if ../tools/rsyslogd -C -N1 -M"$RSYSLOG_MODDIR" -f"${TESTCONF_NM}.conf" \
	>"${RSYSLOG_DYNNAME}.log" 2>&1; then
	echo "FAIL: expected YAML config validation failure for dynErrorFile template without base"
	cat "${RSYSLOG_DYNNAME}.log"
	error_exit 1
fi

content_check "dynErrorFile template 'errfile' has no fixed leading directory" "${RSYSLOG_DYNNAME}.log"

exit_test
