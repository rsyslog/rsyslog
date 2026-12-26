#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Robson Pereira.
#
# Verify the accepted range of the imrelp module parameter maxSessions in
# RainerScript. The oracle is configuration validation: 1 and 2147483647 are
# accepted, 0 and 2147483648 are rejected with a diagnostic. No listener is
# started.
. ${srcdir:=.}/diag.sh init
require_plugin imrelp
if ! ./have_relpEngineSetMaxSessions; then
	echo "SKIP: librelp has no relpEngineSetMaxSessions()"
	skip_test
fi

# $1 - maxSessions value, returns the exit code of the validation run
validate() {
	cat >"${RSYSLOG_DYNNAME}.conf" <<CONF_EOF
module(load="../plugins/imrelp/.libs/imrelp" maxSessions="$1")
input(type="imrelp" port="0")
action(type="omfile" file="${RSYSLOG_DYNNAME}.out")
CONF_EOF
	../tools/rsyslogd -N1 -f"${RSYSLOG_DYNNAME}.conf" -M"$RSYSLOG_MODDIR" >"${RSYSLOG_DYNNAME}.log" 2>&1
}

for value in 1 2147483647; do
	if ! validate $value; then
		echo "FAIL: maxSessions=$value must be accepted"
		cat "${RSYSLOG_DYNNAME}.log"
		error_exit 1
	fi
done

for value in 0 2147483648; do
	if validate $value; then
		echo "FAIL: maxSessions=$value must be rejected"
		cat "${RSYSLOG_DYNNAME}.log"
		error_exit 1
	fi
	if [ $value -eq 0 ]; then
		content_check "parameter 'maxsessions' cannot be less than one (was 0)" "${RSYSLOG_DYNNAME}.log"
	else
		content_check "maxSessions (2147483648) exceeds the largest supported value (2147483647)" \
			"${RSYSLOG_DYNNAME}.log"
	fi
done
exit_test
