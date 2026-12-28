#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verifies that freshStartTail still reads a wildcard-matched file created
# after startup and continues to follow later appends to that same file.
# Added 2018-05-17 by Pascal Withopf, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
export IMFILECHECKTIMEOUT="60"

mkdir $RSYSLOG_DYNNAME.spool
generate_conf
add_conf '
global(workDirectory="'$RSYSLOG_DYNNAME'.spool")
module(load="../plugins/imfile/.libs/imfile")

input(type="imfile" freshStartTail="on" Tag="pro"
	File="'$RSYSLOG_DYNNAME'.input.*")

input(type="imfile" freshStartTail="on" Tag="canary"
	File="'$RSYSLOG_DYNNAME'.canary.*")

template(name="outfmt" type="string" string="%msg%\n")

:syslogtag, contains, "pro" action(type="omfile" File=`echo $RSYSLOG_OUT_LOG`
	template="outfmt")

:syslogtag, contains, "canary" action(type="omfile"
	File="'$RSYSLOG_DYNNAME'.canary-out.log" template="outfmt")
'
startup
# freshStartTail makes imfile skip the content of every file that exists
# when its initial poll run happens, and the startup marker does not prove
# that this run is over. A file written too early is therefore never read.
# Write a new canary file every second until one of them is read: imfile
# reads a file from its start only after the initial poll run.
canary_seen="no"
for ((i = 0; i < TB_TEST_TIMEOUT; ++i)); do
	echo "canary $i" > "$RSYSLOG_DYNNAME.canary.$i"
	for ((j = 0; j < 10; ++j)); do
		if grep -q "canary" "$RSYSLOG_DYNNAME.canary-out.log" 2>/dev/null; then
			canary_seen="yes"
			break 2
		fi
		./msleep 100
	done
done
if [ "$canary_seen" != "yes" ]; then
	echo "FAIL: imfile did not read any canary file within $TB_TEST_TIMEOUT seconds"
	error_exit 1
fi

echo '{ "id": "jinqiao1"}' > $RSYSLOG_DYNNAME.input.a
content_check_with_count '{ "id": "jinqiao1"}' 1 $IMFILECHECKTIMEOUT
wait_queueempty
# Let imfile settle after the first read before checking that later appends to
# the same post-startup wildcard file are followed.
./msleep 1000

echo '{ "id": "jinqiao2"}' >> $RSYSLOG_DYNNAME.input.a
content_check_with_count '{ "id": "jinqiao2"}' 1 $IMFILECHECKTIMEOUT

shutdown_when_empty
wait_shutdown
exit_test
