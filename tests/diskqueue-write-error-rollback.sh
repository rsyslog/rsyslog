#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that a classic disk queue takes back a record whose write failed
# part-way, instead of appending the next record to the fragment.
# A file size limit (RLIMIT_FSIZE) makes the write to the queue file stop in
# the middle of a record. The limit is then lifted and a second set of
# messages is enqueued behind that point.
# Pass: every message of the second set is in the output file, and rsyslogd's
# own messages (.started file) report no queue corruption. With a fragment
# left in the queue file, dequeue runs into it: the message written behind
# the fragment is lost and corruption is reported.
# The write error is looked up in rsyslogd's stderr, because it cannot pass
# through the queue that is failing at that moment.
# diskqueue-write-error-rollback-cry.sh runs the same scenario with an
# encrypted queue file (DISKQUEUE_ROLLBACK_CRY_PARAMS).
. ${srcdir:=.}/diag.sh init
# lifts the file size limit of the running rsyslogd (Linux only)
check_command_available prlimit

RSYSLOGD_LOG="${RSYSLOG_DYNNAME}.rsyslogd.log"
export RS_REDIR=">>$RSYSLOGD_LOG 2>&1"

generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
main_queue(queue.type="disk" queue.filename="mainq" '"${DISKQUEUE_ROLLBACK_CRY_PARAMS:-}"')

template(name="outfmt" type="string" string="%msg:F,58:2%\n")

# the first set (msgnum 0...) only fills the queue file, the second set
# starts at msgnum 1000
if $msg contains "msgnum:00001" then
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'

# Soft limit only, so that it can be lifted again. bash counts in 1024-byte
# blocks: the queue file cannot grow beyond 64 KiB, which is far less than
# the first set needs.
ulimit -S -f 64
startup
ulimit -S -f unlimited

injectmsg 0 300
wait_content "mainq.00000001.*write error" "$RSYSLOGD_LOG"

prlimit --pid "$(getpid)" --fsize=unlimited
injectmsg 1000 100

# The output is checked before shutdown as well: a queue that lost count of
# its records because of the fragment may never report itself empty. The
# single queue worker writes in order, so the last message being there means
# that all others have been processed.
wait_content "00001099"
seq_check 1000 1099

shutdown_when_empty
wait_shutdown
seq_check 1000 1099
check_not_present "corruption" "${RSYSLOG_DYNNAME}.started"

exit_test
