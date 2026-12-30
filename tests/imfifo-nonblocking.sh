#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: imfifo must keep its pipe descriptors non-blocking
#
# Intent: all configured pipes share one input thread, which poll()s them and
# then read()s the ready ones. Readiness can disappear before read() runs (a
# second reader of the same FIFO drains it, or a writer queues an empty pipe
# buffer). With a blocking descriptor the thread then sleeps in read() and no
# other pipe is served until this pipe gets new data.
#
# The race itself cannot be scheduled reliably from a shell test, so the
# oracle checks the invariant that defuses it: the descriptor rsyslogd holds
# on the FIFO has O_NONBLOCK set (flags in /proc/<pid>/fdinfo). A message is
# passed through first to prove the descriptor is the one in use.
. ${srcdir:=.}/diag.sh init
require_plugin imfifo
if [ ! -d /proc/self/fdinfo ]; then
	skip_test "needs /proc/<pid>/fdinfo"
fi
generate_conf
add_conf '
module(load="../plugins/imfifo/.libs/imfifo")
input(type="imfifo" file="'$RSYSLOG_DYNNAME'.fifo" tag="pro:")
template(name="outfmt" type="string" string="%msg%\n")
if $syslogtag == "pro:" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
rm -f "$RSYSLOG_DYNNAME.fifo"
mkfifo "$RSYSLOG_DYNNAME.fifo"
startup
echo "probe" > "$RSYSLOG_DYNNAME.fifo"
wait_content "probe"
pid=$(getpid)
fifo="$(pwd)/$RSYSLOG_DYNNAME.fifo"
flags=
for fd in /proc/$pid/fd/*; do
	if [ "$(readlink "$fd")" = "$fifo" ]; then
		flags=$(awk '/^flags:/ {print $2}' "/proc/$pid/fdinfo/${fd##*/}")
		break
	fi
done
shutdown_when_empty
wait_shutdown
if [ -z "$flags" ]; then
	echo "FAIL: no descriptor of rsyslogd refers to $fifo"
	error_exit 1
fi
if [ $(( 8#$flags & 8#4000 )) -eq 0 ]; then
	echo "FAIL: FIFO descriptor is blocking (flags $flags)"
	error_exit 1
fi
exit_test
