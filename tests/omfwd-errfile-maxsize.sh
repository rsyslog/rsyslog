#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# part of the rsyslog project, released under ASL 2.0
# Checks action.errorfile.maxsize: omfwd cannot reach its target (invalid
# network namespace), so every message ends up in the error file. The file
# must stay within the limit and only hold complete JSON records; the record
# that would cross the limit is dropped, not cut.
. ${srcdir:=.}/diag.sh init

export MAX_ERROR_SIZE=1999

generate_conf
add_conf '
action(type="omfwd" target="1.2.3.4" port="1234" Protocol="tcp" NetworkNamespace="doesNotExist"
       action.errorfile="'$RSYSLOG2_OUT_LOG'" action.errorfile.maxsize="'$MAX_ERROR_SIZE'")
'
startup
shutdown_when_empty
wait_shutdown
check_file_exists ${RSYSLOG2_OUT_LOG}
errfile_records_check ${RSYSLOG2_OUT_LOG} ${MAX_ERROR_SIZE}
exit_test
