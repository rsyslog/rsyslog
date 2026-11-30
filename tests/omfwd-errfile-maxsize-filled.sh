#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# part of the rsyslog project, released under ASL 2.0
# Checks that action.errorfile.maxsize counts content that is already in the
# error file: the file starts with INITIAL_FILE_SIZE bytes, leaving room for
# a few records only. Afterwards the file must be within the limit and the
# appended part must consist of complete JSON records.
. ${srcdir:=.}/diag.sh init
ERRFILE="$RSYSLOG_DYNNAME.err"
export MAX_ERROR_SIZE=1999
export INITIAL_FILE_SIZE=$((MAX_ERROR_SIZE - 1000))
dd if=/dev/urandom of=${ERRFILE} bs=1 count=${INITIAL_FILE_SIZE} 2>/dev/null
generate_conf
add_conf '
action(type="omfwd" target="1.2.3.4" port="1234" Protocol="tcp" NetworkNamespace="doesNotExist"
       action.errorfile="'$ERRFILE'" action.errorfile.maxsize="'$MAX_ERROR_SIZE'")
'
startup
shutdown_when_empty
wait_shutdown
check_file_exists ${ERRFILE}
errfile_records_check ${ERRFILE} ${MAX_ERROR_SIZE} ${INITIAL_FILE_SIZE}
exit_test
