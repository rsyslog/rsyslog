#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0

# This test checks that omprog restarts the external program when it
# terminates prematurely, and that it does so without leaking file
# descriptors. Two cases are checked: termination of the program when
# omprog is going to write to the pipe (to send a message to the
# program), and when omprog is going to read from the pipe (when it
# is expecting the program to confirm the last message).

# The output variant also checks the exact stderr transcript. Wait for
# each signal to take effect and sample the daemon with imdiag idle at
# both endpoints. No descriptor is filtered out of the comparison.
# The standard testbench timeout bounds these waits on slow builders.
# Elapsed time is never used as evidence that the peer or child has exited.

. "${srcdir:=.}/diag.sh" init
check_command_available lsof

capture_output=${1:-}
output_option=
if [[ "$capture_output" == --outfile ]]; then
    output_option='output=`echo $RSYSLOG2_OUT_LOG`'
fi

generate_conf
add_conf '
module(load="../plugins/omprog/.libs/omprog")

template(name="outfmt" type="string" string="%msg%\n")

:msg, contains, "msgnum:" {
    action(
        type="omprog"
        binary="'$RSYSLOG_DYNNAME'.omprog-restart-terminated-bin.sh"
        template="outfmt"
        name="omprog_action"
        queue.type="Direct"  # the default; facilitates sync with the child process
        confirmMessages="on"  # facilitates sync with the child process
        action.resumeRetryCount="3"
        action.resumeInterval="1"
        action.reportSuspensionContinuation="on"
        signalOnClose="off"
        '"$output_option"'
    )
}
'
if [[ "$capture_output" != --outfile ]]; then
    add_conf '
syslog.* {
    action(type="omfile" template="outfmt" file=`echo $RSYSLOG2_OUT_LOG`)
}
'
fi

# We need a test-specific program name, as the test needs to signal the child process
cp -f "$srcdir/testsuites/omprog-restart-terminated-bin.sh" "$RSYSLOG_DYNNAME.omprog-restart-terminated-bin.sh" || error_exit 1

# On Solaris 10, the output of ps is truncated for long process names; use /usr/ucb/ps instead:
if [[ $(uname) = "SunOS" && $(uname -r) = "5.10" ]]; then
    function get_child_pid {
        /usr/ucb/ps -awwx | grep "$RSYSLOG_DYNNAME.[o]mprog-restart-terminated-bin.sh" | awk '{ print $1 }'
    }
else
    function get_child_pid {
        ps -ef | grep "$RSYSLOG_DYNNAME.[o]mprog-restart-terminated-bin.sh" | awk '{ print $2 }'
    }
fi

# The last diagtalker has exited, but the server may still own its accepted
# socket. Require a live listener and no peer before taking a fresh snapshot.
# No imdiag requests are issued between this check and the unfiltered lsof.
snapshot_files() {
    local snapshot=$1 deadline=$((SECONDS + TB_TEST_TIMEOUT)) sockets
    while :; do
        sockets=$(lsof -nP -a -p "$daemon_pid" -iTCP:"$IMDIAG_PORT") || error_exit 1
        if [[ "$sockets" == *"(LISTEN)"* && "$sockets" != *"->"* ]]; then
            break
        fi
        if (( SECONDS >= deadline )); then
            echo "imdiag did not return to listening only"
            echo "$sockets"
            error_exit 1
        fi
        rst_msleep 50
    done
    lsof -nP -p "$daemon_pid" > "$snapshot" || error_exit 1
}

# Check numeric descriptors separately so that changes in mapped files
# cannot cancel a leak in the original full lsof line count.
file_counts() {
    awk '
        NR == 1 { for (i = 1; i <= NF; ++i) if ($i == "FD") col = i }
        col && $col ~ /^[0-9]/ { ++fds }
        END { if (!fds) exit 1; print fds " descriptors, " NR " lsof lines" }
    ' "$1"
}

signal_child() {
    local signal=$1 child=$2
    if [[ ! "$child" =~ ^[1-9][0-9]*$ ]] || ! kill -s "$signal" "$child"; then
        echo "Could not signal a unique omprog child: '$child' ($signal)"
        error_exit 1
    fi
}

# omprog can reap the child only when the next write detects the broken
# pipe. A zombie has already closed its descriptors and is ready for that write.
wait_child_exit() {
    local child=$1 deadline=$((SECONDS + TB_TEST_TIMEOUT)) state column=stat
    if [[ $(uname) == SunOS ]]; then column=s; fi
    while kill -0 "$child" 2>/dev/null; do
        if ! state=$(ps -p "$child" -o "$column="); then
            if ! kill -0 "$child" 2>/dev/null; then return; fi
            error_exit 1
        fi
        if [[ "$state" =~ ^[[:space:]]*Z ]]; then return; fi
        if (( SECONDS >= deadline )); then
            echo "omprog child $child still alive (state $state)"
            error_exit 1
        fi
        rst_msleep 50
    done
}

# imdiag and even the startup banner can precede the PID file rename
# and directory fsync. Wait for the main thread to finish both before
# taking the first full descriptor snapshot. Keep the debug log open
# for both snapshots and keep checking descriptor inheritance.
export RSYSLOG_DEBUG="debug nologfuncflow noprintmutexaction nostdout"
export RSYSLOG_DEBUGLOG="$PWD/$RSYSLOG_DYNNAME.init.log"
startup
wait_content "RSYSLOGD INITIALIZED" "$RSYSLOG_DEBUGLOG"
injectmsg 0 1
wait_queueempty
if [[ "$capture_output" == --outfile ]]; then
    # The independent capture thread opens its file on the first write.
    wait_content "Received msgnum:00000000:" "$RSYSLOG2_OUT_LOG"
fi

daemon_pid=$(getpid) || error_exit 1
start_files="$RSYSLOG_DYNNAME.start.lsof"
end_files="$RSYSLOG_DYNNAME.end.lsof"
snapshot_files "$start_files"
start_fd_count=$(file_counts "$start_files") || error_exit 1

injectmsg 1 1
injectmsg 2 1
wait_queueempty

child_pid_1=$(get_child_pid)
signal_child USR1 "$child_pid_1"
wait_content "Received SIGUSR1, will terminate after the next message"

injectmsg 3 1
injectmsg 4 1
wait_queueempty

child_pid_2=$(get_child_pid)
signal_child TERM "$child_pid_2"
wait_content "Received SIGTERM, terminating"
wait_child_exit "$child_pid_2"

injectmsg 5 1
injectmsg 6 1
injectmsg 7 1
wait_queueempty

child_pid_3=$(get_child_pid)
signal_child KILL "$child_pid_3"
wait_child_exit "$child_pid_3"

injectmsg 8 1
injectmsg 9 1
wait_queueempty

snapshot_files "$end_files"
end_fd_count=$(file_counts "$end_files") || error_exit 1
if [[ "$capture_output" != --outfile ]]; then
    child_pid_4=$(get_child_pid)
    [[ "$child_pid_4" =~ ^[1-9][0-9]*$ ]] || error_exit 1
    child_files=$(lsof -nP -a -d 0-65535 -p "$child_pid_4") || error_exit 1
    child_lsof=$(awk '$4 != "255r" { print $4 " " $9 }' <<< "$child_files")
fi

shutdown_when_empty
wait_shutdown

export EXPECTED="Starting
Received msgnum:00000000:
Received msgnum:00000001:
Received msgnum:00000002:
Received SIGUSR1, will terminate after the next message
Received msgnum:00000003:
Terminating without confirming the last message
Starting
Received msgnum:00000003:
Received msgnum:00000004:
Received SIGTERM, terminating
Starting
Received msgnum:00000005:
Received msgnum:00000006:
Received msgnum:00000007:
Starting
Received msgnum:00000008:
Received msgnum:00000009:
Terminating normally"
cmp_exact "$RSYSLOG_OUT_LOG"

if [[ "$capture_output" == --outfile ]]; then
    # Every child transcript line must also have reached the output file.
    EXPECTED=$(printf '%s\n' "$EXPECTED" | sed 's/^/[stderr] /')
    cmp_exact "$RSYSLOG2_OUT_LOG"
fi

if [[ "$start_fd_count" != "$end_fd_count" ]]; then
    echo "file descriptor mismatch: started with $start_fd_count, ended with $end_fd_count"
    cat "$start_files" "$end_files"
    error_exit 1
fi

if [[ "$capture_output" == --outfile ]]; then
    exit_test
fi

# Check that the child process does not inherit open fds from rsyslog
# (apart from the pipes), and that stderr is redirected to /dev/null.
# Ignore fd 255, which bash opens for internal use.

EXPECTED_CHILD_LSOF="FD NAME
0r pipe
1w pipe
2w /dev/null"

# On Solaris, lsof gives this alternate output:
EXPECTED_CHILD_LSOF_2="FD NAME
0u (fifofs)
1u (fifofs)
2w "

if [[ "$child_lsof" != "$EXPECTED_CHILD_LSOF" && "$child_lsof" != "$EXPECTED_CHILD_LSOF_2" ]]; then
    echo "unexpected open files for child process:"
    echo "$child_lsof"
    error_exit 1
fi

# Check also that child process terminations are reported correctly.
# When the reportChildProcessExits global parameter is "errors" (the default),
# only non-zero exit codes are reported.
content_check "(pid $child_pid_1) terminated; will be restarted" $RSYSLOG2_OUT_LOG
custom_assert_content_missing "(pid $child_pid_1) exited with status" $RSYSLOG2_OUT_LOG
content_check "(pid $child_pid_2) terminated; will be restarted" $RSYSLOG2_OUT_LOG
content_check "(pid $child_pid_2) exited with status 1" $RSYSLOG2_OUT_LOG
content_check "(pid $child_pid_3) terminated; will be restarted" $RSYSLOG2_OUT_LOG
content_check "(pid $child_pid_3) terminated by signal 9" $RSYSLOG2_OUT_LOG

exit_test
