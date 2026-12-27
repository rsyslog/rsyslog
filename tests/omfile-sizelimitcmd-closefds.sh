#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# intent: a program started via execProg() (omfile rotation.sizeLimitCommand,
# $outchannel, omshell) must not inherit rsyslogd's open file descriptors, in
# particular not the sockets of the inputs.
#
# oracle: the rotation command records every descriptor above stderr it was
# started with, read from /proc/<pid>/fd, and then writes a "done" marker.
# rsyslogd waits for the command, so the report is complete after shutdown.
# The test passes if the marker is there and no descriptor was recorded. The
# imtcp listener guarantees that rsyslogd has a socket that could be inherited.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
if [ ! -d /proc/$$/fd ]; then
	echo "no /proc/<pid>/fd on this platform - skipping test"
	skip_test
fi
export NUMMESSAGES=10000
# The shell's own handle on the script is not an inherited descriptor, and the
# handle the glob itself used to read the directory is gone when we look at it.
echo '#!/bin/bash
for f in /proc/$$/fd/*; do
	fd=${f##*/}
	if [ "$fd" -gt 2 ] && [ -e "$f" ] && ! [ "$f" -ef "$0" ]; then
		echo "inherited fd $fd: $(readlink "$f")" >> '$RSYSLOG_DYNNAME'.fdreport
	fi
done
echo "fd check done" >> '$RSYSLOG_DYNNAME'.fdreport
mv -f "$1" "$1.prev"
'   > $RSYSLOG_DYNNAME.rotate.sh
chmod +x $RSYSLOG_DYNNAME.rotate.sh
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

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
cat $RSYSLOG_DYNNAME.fdreport
content_check "fd check done" $RSYSLOG_DYNNAME.fdreport
check_not_present "inherited fd" $RSYSLOG_DYNNAME.fdreport
exit_test
