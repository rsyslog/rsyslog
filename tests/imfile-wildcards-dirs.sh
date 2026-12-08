#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# imfile (inotify) with a wildcard in the directory part (input.*/*.logfile):
# ten directories with one file each are created after startup and must each
# be picked up. Oracle: content_check_with_count polls (bounded by
# IMFILECHECKTIMEOUT) until all ten messages arrived.
. $srcdir/diag.sh check-inotify
. ${srcdir:=.}/diag.sh init
export IMFILEINPUTFILES="10"
export IMFILECHECKTIMEOUT="60"

mkdir "$RSYSLOG_DYNNAME.work"
generate_conf
add_conf '
/* Filter out busy debug output, comment out if needed */
global(
	debug.whitelist="off"
	debug.files=["rainerscript.c", "ratelimit.c", "ruleset.c", "main Q", "msg.c", "../action.c"]
)

global(workDirectory="./'"$RSYSLOG_DYNNAME"'.work")

module(	load="../plugins/imfile/.libs/imfile" 
	mode="inotify" 
	PollingInterval="1")

input(type="imfile"
	File="./'$RSYSLOG_DYNNAME'.input.*/*.logfile"
	Tag="file:"
	Severity="error"
	Facility="local7"
	addMetadata="on"
)

template(name="outfmt" type="string"
	string="REC %msg:::json%, file %$!metadata!filename%\n")

if $msg contains "msgnum:" then
 action(
   type="omfile"
   file=`echo $RSYSLOG_OUT_LOG`
   template="outfmt"
 )
'
# generate input files first. Note that rsyslog processes it as
# soon as it start up (so the file should exist at that point).

# Start rsyslog now before adding more files
startup

for i in $(seq 1 $IMFILEINPUTFILES);
do
	mkdir $RSYSLOG_DYNNAME.input.dir$i
	./inputfilegen -m 1 -i $((i - 1)) > $RSYSLOG_DYNNAME.input.dir$i/file.tmp
	mv $RSYSLOG_DYNNAME.input.dir$i/file.tmp $RSYSLOG_DYNNAME.input.dir$i/file.logfile
done
ls -d $RSYSLOG_DYNNAME.input.*

# Content check with timeout
content_check_with_count "REC msgnum:" $IMFILEINPUTFILES $IMFILECHECKTIMEOUT

for i in $(seq 1 $IMFILEINPUTFILES);
do
	rm -rf $RSYSLOG_DYNNAME.input.dir$i/
done

shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown	# we need to wait until rsyslogd is finished!
exit_test
