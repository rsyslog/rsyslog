#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check missing arguments and require a single-field size increment,
# including its encoded width when the new size gains a decimal digit.
# add 2018-11-13 by Jan Gerhards, released under ASL 2.0

. ${srcdir:=.}/diag.sh init

output="$RSYSLOG_DYNNAME.output"
if ./mangle_qi > "$output" 2>&1; then
	echo "mangle_qi accepted a missing queue filename"
	error_exit 1
fi
content_check "-q option MUST be specified" "$output"

printf '%s\n' '!OPB:1:queue:1:' '+iQueueSize:2:2:99:' '>End' > "$RSYSLOG_DYNNAME.input"
printf '%s\n' '!OPB:1:queue:1:' '+iQueueSize:2:3:100:' '>End' > "$RSYSLOG_DYNNAME.expected"
./mangle_qi -q "$RSYSLOG_DYNNAME.input" > "$output" || error_exit 1
cmp_exact_file "$RSYSLOG_DYNNAME.expected" "$output"
exit_test
