#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The same property regex must match on first use and on later messages that
# reuse the cached compiled regex. Oracle: both injected messages produce a
# "hit" line.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
template(name="ok" type="string" string="hit\n")
:msg, regex, "msgnum:[0-9]" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="ok")
'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown
EXPECTED='hit
hit'
cmp_exact "$RSYSLOG_OUT_LOG"
exit_test
