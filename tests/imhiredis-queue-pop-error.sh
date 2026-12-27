#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Check that imhiredis in queue mode backs off when Redis answers its POP
# commands with an error reply, instead of sending them again at once.
# The key is a string while imhiredis polls it (POP fails with WRONGTYPE),
# then it is made a list again and filled. The test passes if Redis has
# received only a few RPOP commands while the error lasted (without a
# back-off it receives many thousands per second) and if the entries
# pushed afterwards are delivered.
# IMHIREDIS_POP_ERROR_YAML=1 configures the input through the YAML frontend
# (used by yaml-imhiredis-queue-pop-error.sh).
. ${srcdir:=.}/diag.sh init

start_redis

redis_command "SET mykey notalist"

generate_conf
add_conf '
global(localhostname="server")
module(load="../contrib/imhiredis/.libs/imhiredis")
template(name="outfmt" type="string" string="%$/num% %msg%\n")
ruleset(name="redis") {
  set $/num = cnum($/num + 1);
  action(type="omfile"
            file="'$RSYSLOG_OUT_LOG'"
            template="outfmt")
}

action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
if [ "${IMHIREDIS_POP_ERROR_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
inputs:
  - type: imhiredis
    server: "127.0.0.1"
    port: "$REDIS_RANDOM_PORT"
    key: mykey
    mode: queue
    ruleset: redis
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
input(type="imhiredis"
        server="127.0.0.1"
        port="'$REDIS_RANDOM_PORT'"
        key="mykey"
        mode="queue"
        ruleset="redis")
'
fi
startup

wait_content "error while POP'ing key 'mykey'"

# Leave the key as it is for a moment, then ask Redis how often it was POP'ed
rst_msleep 3000
rpop_calls=$(redis_command "INFO commandstats" | sed -n 's/^cmdstat_rpop:calls=\([0-9]*\).*/\1/p')
echo "RPOP commands received by Redis while the key had the wrong type: ${rpop_calls:-unknown}"
# one batch (10 commands) per connection attempt is expected
if [ -z "$rpop_calls" ] || [ "$rpop_calls" -gt 100 ]; then
	echo "FAIL: imhiredis did not back off after an error reply to POP"
	error_exit 1
fi

redis_command "DEL mykey"
redis_command "RPUSH mykey message1"
redis_command "RPUSH mykey message2"
redis_command "RPUSH mykey message3"

wait_content '3 message1'

shutdown_when_empty
wait_shutdown

stop_redis

content_check 'sleeping 10 seconds before retrying'
# Opposite order
content_check '1 message3'
content_check '2 message2'
content_check '3 message1'

# Removes generated configuration file, log and pid files
cleanup_redis

exit_test
