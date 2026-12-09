#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Regression test: a "*.log" wildcard input must ignore a symlink that
# points to a directory (or anything else that is not a regular file).
# imfile used to register such a target as an active object of the file
# edge and watch it as a directory; the next rename inside that directory
# made in_processEvent() follow the leaf node's NULL edge list and the
# daemon crashed. Related to https://github.com/rsyslog/rsyslog/issues/8174
# (same process_symlink() edge handling).
# Setup: one regular log and one "*.log" symlink to a directory, both in
# the watched directory. Stimulus: rename a file inside the linked
# directory, then append to the regular log. Oracle: rsyslogd is still
# alive and delivers exactly the two lines of the regular log, and the
# symlink is reported as ignored. The 60 s value is only an upper bound
# for waiting on output under a loaded CI host.
# This is part of the rsyslog testbench, released under ASL 2.0
. "${srcdir:=.}"/diag.sh init
. "$srcdir"/diag.sh check-inotify
export IMFILECHECKTIMEOUT="60"
mkdir "$RSYSLOG_DYNNAME.statefiles" "$RSYSLOG_DYNNAME.logs" "$RSYSLOG_DYNNAME.logs/linkeddir"
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile"
       statefile.directory="'${RSYSLOG_DYNNAME}'.statefiles"
       mode="inotify")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.logs/*.log" Tag="file:")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfile" file="'${RSYSLOG_OUT_LOG}'" template="outfmt")
else
	action(type="omfile" file="'${RSYSLOG_DYNNAME}'.othermsg")
'
./inputfilegen -m 1 > "$RSYSLOG_DYNNAME.logs/app.log"
touch "$RSYSLOG_DYNNAME.logs/linkeddir/a"
ln -s "$(pwd)/$RSYSLOG_DYNNAME.logs/linkeddir" "$RSYSLOG_DYNNAME.logs/dir.log"
startup
content_check_with_count "0000000" 1 $IMFILECHECKTIMEOUT

# a rename inside the linked directory used to crash rsyslogd
mv "$RSYSLOG_DYNNAME.logs/linkeddir/a" "$RSYSLOG_DYNNAME.logs/linkeddir/b"
./inputfilegen -m 1 -i 1 >> "$RSYSLOG_DYNNAME.logs/app.log"
content_check_with_count "0000000" 2 $IMFILECHECKTIMEOUT

shutdown_when_empty
wait_shutdown
content_check --regex "symlink .*dir.log.* not a regular file - ignored" "$RSYSLOG_DYNNAME.othermsg"
export EXPECTED='00000000
00000001'
cmp_exact
exit_test
