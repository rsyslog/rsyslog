#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This is part of the rsyslog testbench, licensed under ASL 2.0
# Verify this imhttp POST-payload variant while the HTTP listener uses an
# OS-assigned port. The HTTP status and configured output checks are the oracle.
# Keys that are a prefix of a valid token, or a valid token plus extra
# characters, must be refused as well (the key compare is length-checked
# and does not stop at the first differing byte).

. ${srcdir:=.}/diag.sh init
generate_conf
IMHTTP_PORT_FILE="$RSYSLOG_DYNNAME.imhttp.port"
add_conf '
template(name="outfmt" type="string" string="%msg%\n")
module(load="../contrib/imhttp/.libs/imhttp"
       ports="0"
       listenPortFileName="'$IMHTTP_PORT_FILE'")
input(type="imhttp" endpoint="/postrequest"
      ruleset="ruleset"
      apiKeyFile="'$srcdir'/testsuites/imhttp-apikeys.txt")
ruleset(name="ruleset") {
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
startup
assign_file_content IMHTTP_PORT "$IMHTTP_PORT_FILE"

ret=$(curl -s -o /dev/null -w '%{http_code}' \
  -H 'Authorization: ApiKey wrong-token' \
  -H Content-Type:application/json \
  http://localhost:$IMHTTP_PORT/postrequest \
  -d '[{"foo":"bar"}]')
if [ "$ret" != "401" ]; then
  echo "ERROR: expected 401 for invalid API key, got $ret"
  error_exit 1
fi

for key in secret-token secret-token-1x secret-token-11; do
  ret=$(curl -s -o /dev/null -w '%{http_code}' \
    -H "Authorization: ApiKey $key" \
    -H Content-Type:application/json \
    http://localhost:$IMHTTP_PORT/postrequest \
    -d '[{"foo":"bar"}]')
  if [ "$ret" != "401" ]; then
    echo "ERROR: expected 401 for API key '$key', got $ret"
    error_exit 1
  fi
done

ret=$(curl -s -o /dev/null -w '%{http_code}' \
  -H 'Authorization: ApiKey secret-token-1' \
  -H Content-Type:application/json \
  http://localhost:$IMHTTP_PORT/postrequest \
  -d '[{"foo":"bar"}]')
if [ "$ret" != "200" ]; then
  echo "ERROR: expected 200 for valid API key, got $ret"
  error_exit 1
fi

wait_queueempty
shutdown_when_empty
wait_shutdown
content_check '[{"foo":"bar"}]'
exit_test
