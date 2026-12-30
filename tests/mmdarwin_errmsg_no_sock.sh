#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# add 2019-04-02 by Rainer Gerhards, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../contrib/mmdarwin/.libs/mmdarwin")
action(type="mmdarwin" socketpath="/invalid" key="invalid" fields="invalid")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'

# The diagnostic confirms the failed connection. After the queue drains,
# repeated attempts must not leave additional open sockets on Linux.
startup
pid=$(cat "$RSYSLOG_PIDBASE.pid")
count_sockets() {
    find "/proc/$pid/fd" -lname 'socket:*' 2>/dev/null | wc -l
}
wait_queueempty
if [ -d "/proc/$pid/fd" ]; then before=$(count_sockets); fi
injectmsg 0 10
wait_queueempty
if [ -d "/proc/$pid/fd" ]; then
    after=$(count_sockets)
    # One imdiag connection may still be closing after the queue check.
    [ "$after" -le "$((before + 1))" ] || error_exit 1
fi
shutdown_when_empty
wait_shutdown
content_check --regex "error connecting to Darwin.*/invalid"
exit_test
