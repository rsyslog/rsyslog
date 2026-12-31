#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verifies that freshStartTail still reads a wildcard-matched file created
# after startup and continues to follow later appends to that same file.
# Each expected line must be in the output exactly once. The canary loop
# below makes sure the files are created after imfile's initial poll run;
# see the comment there.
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
# Each canary is written completely under a name outside the watched
# wildcard and then renamed into it. Created in place it would be visible
# while still empty; the initial run could then skip to its end at size
# zero and read the line once it is written, although that run is not over.
canary_seen="no"
for ((i = 0; i < TB_TEST_TIMEOUT; ++i)); do
	echo "canary $i" > "$RSYSLOG_DYNNAME.newcanary"
	mv "$RSYSLOG_DYNNAME.newcanary" "$RSYSLOG_DYNNAME.canary.$i"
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

# The same on the wildcard under test: a file created there after the
# initial poll run must be read from its start, exactly once.
echo '{ "id": "canary"}' > $RSYSLOG_DYNNAME.input.canary
content_check_with_count '{ "id": "canary"}' 1 $IMFILECHECKTIMEOUT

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
