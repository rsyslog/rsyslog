#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that imhttp reports octet-count framing errors only for the first
# malformed frame of a request.
# One request body holds 50 frames "0x" (no SP after the count, count is 0)
# and then the valid frame "5 hello". The test passes if the two error messages
# for a bad frame are logged exactly once each and "hello" is still received.
. ${srcdir:=.}/diag.sh init
check_command_available timeout
generate_conf
IMHTTP_PORT_FILE="$RSYSLOG_DYNNAME.imhttp.port"
BODY=${RSYSLOG_DYNNAME}.octet-body
add_conf '
global(processInternalMessages="on")
module(load="../contrib/imhttp/.libs/imhttp"
       ports="0"
       listenPortFileName="'$IMHTTP_PORT_FILE'")
input(type="imhttp" endpoint="/postrequest"
      supportoctetcountedframing="on")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content IMHTTP_PORT "$IMHTTP_PORT_FILE"

for i in $(seq 50); do printf '0x'; done > $BODY
printf '5 hello' >> $BODY

ret=$(timeout 10 curl -s -o /dev/null --write-out '%{http_code}' \
  --data-binary @"$BODY" http://localhost:$IMHTTP_PORT/postrequest)
echo "response: $ret"
if [ "$ret" != "200" ]; then
	echo "ERROR: request with malformed octet counts did not complete successfully"
	error_exit 1
fi

wait_queueempty
shutdown_when_empty
wait_shutdown
content_count_check "Framing Error in received TCP message" 2
content_check "hello"
exit_test
