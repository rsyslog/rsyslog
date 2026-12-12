#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# imfile (inotify mode) must survive a monitored file being renamed to a name
# outside the wildcard and then written to. The old watch descriptor still
# fires for the renamed file; imfile must ignore that quietly instead of
# emitting "internal error? inotify provided watch descriptor".
#
# Oracle (no fixed sleeps): (1) all first-batch messages arrive, (2) a second
# batch is written to a fresh wildcard-matching file after the rename+append;
# once it has been fully consumed, every inotify event queued before it
# (including the stale one) has been handled, (3) after shutdown (log flushed)
# the internal-error text must be absent from the internal-message log, and
# (4) the output must form the complete sequence 0..2*TESTMESSAGES-1
# (seq_check).
. $srcdir/diag.sh check-inotify-only
. ${srcdir:=.}/diag.sh init
export TESTMESSAGES=10000
export RETRIES=50
export TESTMESSAGESFULL=$((2 * TESTMESSAGES - 1))
renamed_file="$RSYSLOG_DYNNAME.renamed.log"   # deliberately outside the wildcard
internal_log="$RSYSLOG_DYNNAME.errmsgs"

generate_conf
add_conf '
$WorkDirectory '$RSYSLOG_DYNNAME'.spool

/* Filter out busy debug output */
global(
	debug.whitelist="off"
	debug.files=["rainerscript.c", "ratelimit.c", "ruleset.c", "main Q", "msg.c", "../action.c"]
	)

module(load="../plugins/imfile/.libs/imfile" mode="inotify" PollingInterval="1")

input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input.*.log" Tag="file:"
      Severity="error" Facility="local7" addMetadata="on")
/* a wildcard whose directory does not exist must not disturb the test */
input(type="imfile" File="/does/not/exist/*.log" Tag="file:"
      Severity="error" Facility="local7" addMetadata="on")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then {
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
} else if $msg contains "imfile:" then {
	action(type="omfile" file="'$internal_log'")
}
'

./inputfilegen -m $TESTMESSAGES > $RSYSLOG_DYNNAME.input.1.log
ls -l $RSYSLOG_DYNNAME.input*

startup
wait_file_lines $RSYSLOG_OUT_LOG $TESTMESSAGES $RETRIES

# rename out of the wildcard, then append: this triggers the stale watch event
mv $RSYSLOG_DYNNAME.input.1.log $renamed_file
printf 'testmessage1\ntestmessage2\n' >> $renamed_file

# second batch goes to a new, wildcard-matching file; once all of it has been
# consumed, every event queued before it (including the stale one) was handled
./inputfilegen -m $TESTMESSAGES -i $TESTMESSAGES >> $RSYSLOG_DYNNAME.input.2.log
ls -l $RSYSLOG_DYNNAME.input*
wait_file_lines $RSYSLOG_OUT_LOG $((2 * TESTMESSAGES)) $RETRIES

shutdown_when_empty
wait_shutdown

# check the internal-message log only now: shutdown has flushed and closed it
if [ -f "$internal_log" ] && grep -q "imfile: internal error? inotify provided watch descriptor" "$internal_log"; then
	echo "FAIL: imfile reported an inotify event for the renamed file"
	cat "$internal_log"
	error_exit 1
fi
seq_check 0 $TESTMESSAGESFULL
exit_test
