#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Checks that a program started via execProg() (here the omfile
# rotation.sizeLimitCommand) does not inherit the signal mask of the queue
# worker thread that starts it. Workers block almost all signals; with that
# mask in place neither the command nor anything it starts can be ended via
# SIGTERM, so a command that limits its own run time that way (e.g. an upload
# wrapped in timeout(1)) never ends and stalls the worker.
#
# Pass/fail: the rotation command is a bash script that traps SIGTERM and then
# sends SIGTERM to itself. bash keeps the signal mask it was started with, so
# the trap only runs if SIGTERM is not blocked. The trap writes a marker line
# and the test passes only if that line is present (content_check). With the
# inherited mask the signal just stays pending, the script ends normally and
# the marker is missing. No sleeps, no timing.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10000
echo "#!/bin/bash
echo 'rotation command started' >> $RSYSLOG_DYNNAME.rotate.result
trap 'echo \"SIGTERM delivered\" >> $RSYSLOG_DYNNAME.rotate.result' TERM
kill -TERM \$\$
mv -f $RSYSLOG_DYNNAME.channel.log $RSYSLOG_DYNNAME.channel.log.prev
"   > $RSYSLOG_DYNNAME.rotate.sh
chmod +x $RSYSLOG_DYNNAME.rotate.sh
generate_conf
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")

if $msg contains "msgnum:" then {
	action(type="omfile" file="'$RSYSLOG_DYNNAME.channel.log'" template="outfmt"
		rotation.sizeLimit="50k"
		rotation.sizeLimitCommand="./'$RSYSLOG_DYNNAME.rotate.sh'")
}
'
startup
injectmsg
shutdown_when_empty
wait_shutdown
content_check "rotation command started" $RSYSLOG_DYNNAME.rotate.result
content_check "SIGTERM delivered" $RSYSLOG_DYNNAME.rotate.result
exit_test
