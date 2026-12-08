#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# Checks action.errorfile.maxsize when the error file is already larger than
# the limit at startup (e.g. the limit was lowered, or another action shares
# the file). omfwd cannot reach its target, so errors are produced, but
# nothing may be written: the oracle is that the file is byte-for-byte
# unchanged after shutdown and rsyslogd terminated normally.
. ${srcdir:=.}/diag.sh init
ERRFILE="$RSYSLOG_DYNNAME.err"
export MAX_ERROR_SIZE=1999
dd if=/dev/urandom of=${ERRFILE} bs=1 count=$((MAX_ERROR_SIZE + 100)) 2>/dev/null
file_size_check ${ERRFILE} $((MAX_ERROR_SIZE + 100)) # fixture really is above the limit
cp ${ERRFILE} ${ERRFILE}.orig
generate_conf
add_conf '
action(type="omfwd" target="1.2.3.4" port="1234" Protocol="tcp" NetworkNamespace="doesNotExist"
       action.errorfile="'$ERRFILE'" action.errorfile.maxsize="'$MAX_ERROR_SIZE'")
'
startup
shutdown_when_empty
wait_shutdown
if ! cmp -s ${ERRFILE} ${ERRFILE}.orig; then
	echo "FAIL: error file was modified although it was already above the limit"
	error_exit 1
fi
exit_test
