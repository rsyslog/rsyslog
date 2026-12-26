#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# omelasticsearch dynErrorFile accepts only file name templates whose
# message-derived fields have secure path handling (secpath-replace or
# secpath-drop), unlike omfile dynaFile, which keeps unprotected templates
# for backward compatibility.
#
# The oracle uses rsyslogd -N1 config validation, because the action is
# rejected while the configuration is loaded:
# 1. a template with an unprotected property must fail with the
#    dynErrorFile secure path diagnostic;
# 2. the same template must be accepted with
#    compatibility.defaults.secure="strict", which applies secpath-replace
#    to such fields;
# 3. a string template using secpath-replace and a list template using
#    securePath="drop" must be accepted in the default mode.
. ${srcdir:=.}/diag.sh init
require_plugin omelasticsearch

write_conf() {
	cat > "${RSYSLOG_DYNNAME}.conf" <<CONFEOF
$1
module(load="../plugins/omelasticsearch/.libs/omelasticsearch")
$2
action(type="omelasticsearch" server="127.0.0.1" bulkmode="on"
       errorFile="errfile" dynErrorFile="on")
CONFEOF
}

run_check() {
	../tools/rsyslogd -C -N1 -M"$RSYSLOG_MODDIR" -f"${RSYSLOG_DYNNAME}.conf" \
		>"${RSYSLOG_DYNNAME}.log" 2>&1
}

unprotected='template(name="errfile" type="string" string="/var/log/es-errors/%hostname%.err")'

write_conf '' "$unprotected"
if run_check; then
	echo "FAIL: unprotected dynErrorFile template was accepted"
	cat "${RSYSLOG_DYNNAME}.log"
	error_exit 1
fi
content_check "dynErrorFile template 'errfile' has fields without secure path handling" "${RSYSLOG_DYNNAME}.log"

write_conf 'global(compatibility.defaults.secure="strict")' "$unprotected"
if ! run_check; then
	echo "FAIL: dynErrorFile template was rejected in strict secure-defaults mode"
	cat "${RSYSLOG_DYNNAME}.log"
	error_exit 1
fi

write_conf '' 'template(name="errfile" type="string" string="/var/log/es-errors/%hostname:::secpath-replace%.err")'
if ! run_check; then
	echo "FAIL: secpath-replace dynErrorFile template was rejected"
	cat "${RSYSLOG_DYNNAME}.log"
	error_exit 1
fi

write_conf '' 'template(name="errfile" type="list") {
	constant(value="/var/log/es-errors/")
	property(name="hostname" securePath="drop")
	constant(value=".err")
}'
if ! run_check; then
	echo "FAIL: securePath=drop dynErrorFile list template was rejected"
	cat "${RSYSLOG_DYNNAME}.log"
	error_exit 1
fi

exit_test
