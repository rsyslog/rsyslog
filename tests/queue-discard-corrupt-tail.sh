#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Hold the main-queue worker in a direct omprog action after msg0 is written,
# then enqueue two records that stay unread in the Disk queue. After an unclean
# stop, overstate the .qi record count to create an unread corrupt tail. Dequeue
# discards the real records before reaching that tail: the ignore policy retires
# them as a batch, while the default safe policy quarantines the tail and drops
# the batch. Both must remove every record from imdiag's count exactly once. A
# bounded queue-empty acknowledgement detects a stuck counter, the quarantined
# checkpoint verifies safe-mode recovery, and exact output proves the restored
# records were discarded. Ten-second bounds allow loaded-runner scheduling and
# diagnose stuck actions/commands; file/FIFO handshakes establish ordering.
case "${1:-}" in
    '')
        "$0" ignore && "$0" safe
        exit $?
        ;;
    ignore)
        corruption_option='queue.onCorruption="ignore"'
        tail_size=1
        ;;
    safe)
        corruption_option=''
        tail_size=2
        ;;
    *) exit 2 ;;
esac
. ${srcdir:=.}/diag.sh init
require_plugin imdiag
require_plugin omprog
check_command_available timeout
SPOOL_DIR="$RSYSLOG_DYNNAME.spool"
GATE_BINARY="$PWD/$RSYSLOG_DYNNAME.gate"
GATE_READY="$PWD/$RSYSLOG_DYNNAME.gate-ready"
GATE_RELEASE="$PWD/$RSYSLOG_DYNNAME.gate-release"
GATE_PID="$PWD/$RSYSLOG_DYNNAME.gate-pid"
mkfifo "$GATE_RELEASE"
cat > "$GATE_BINARY" <<EOF
#!/bin/bash
printf 'OK\\n'
printf '%s\\n' "\$\$" > "$GATE_PID"
IFS= read -r message || exit 1
printf 'ready\\n' > "$GATE_READY"
IFS= read -r release < "$GATE_RELEASE" || exit 1
printf 'OK\\n'
while IFS= read -r message; do printf 'OK\\n'; done
EOF
chmod +x "$GATE_BINARY"
# Release and reap the helper. The unclean stop leaves it blocked on the FIFO,
# and so does a failure anywhere before that, so this also runs on exit.
release_gate() {
    [ -s "$GATE_PID" ] || return 0
    (timeout 2 bash -c 'printf "release\\n" > "$1"' _ "$GATE_RELEASE") || true
    kill "$(cat "$GATE_PID")" 2>/dev/null || true
    rm -f "$GATE_PID"
}
trap release_gate EXIT
mkdir -p "$SPOOL_DIR"

write_conf() {
    local block_first="$1"
    generate_conf
    add_conf '
global(processInternalMessages="off" workDirectory="'"$SPOOL_DIR"'")
main_queue(queue.type="Disk" queue.filename="dq" queue.size="100"
    queue.workerThreads="1" queue.dequeueBatchSize="1"
    queue.checkpointInterval="1" queue.saveOnShutdown="on"
    '"$corruption_option"' queue.discardMark="3" queue.discardSeverity="0")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if ($msg contains "msgnum:") then
    action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
'
    if [ "$block_first" = yes ]; then
        add_conf '
module(load="../plugins/omprog/.libs/omprog")
if ($msg contains "msgnum:00000000:") then
    action(type="omprog" binary="'"$GATE_BINARY"'" queue.type="Direct"
        confirmMessages="on" signalOnClose="off")
'
    fi
}

write_conf yes
startup
injectmsg 0 1
wait_file_lines "$GATE_READY" 1 10
wait_file_lines "$RSYSLOG_OUT_LOG" 1 10
printf 'injectmsg 1 2\n' | timeout 10 "$TESTTOOL_DIR/diagtalker" -p"$IMDIAG_PORT" || error_exit 1
wait_rsyslog_instance_pid
cp "$RSYSLOG_PIDBASE.pid" "$RSYSLOG_PIDBASE.pid.save"
. "$srcdir/diag.sh" kill-immediate
wait_shutdown "" 10
rm -f "$RSYSLOG_PIDBASE.pid"
release_gate

# Add one stale record for the ignore path and two for safe-mode quarantine.
checkpoint=$(grep '^+iQueueSize:2:1:' "$SPOOL_DIR/dq.qi" | tail -n 1)
if [[ ! "$checkpoint" =~ ^\+iQueueSize:2:1:([0-9]+): ]]; then
    echo "unexpected disk queue checkpoint: $checkpoint"
    error_exit 1
fi
queued_size=${BASH_REMATCH[1]}
if [ "$queued_size" -lt 2 ]; then
    error_exit 1 "expected at least two unread disk records, got $queued_size"
fi
restored_size=$((queued_size + tail_size))
sed "s/^+iQueueSize:2:1:$queued_size:\$/+iQueueSize:2:1:$restored_size:/" "$SPOOL_DIR/dq.qi" > "$SPOOL_DIR/dq.qi.new"
mv "$SPOOL_DIR/dq.qi.new" "$SPOOL_DIR/dq.qi"

write_conf no
startup
printf 'WaitMainQueueEmpty\n' | timeout 10 "$TESTTOOL_DIR/diagtalker" -p"$IMDIAG_PORT" > "$RSYSLOG_DYNNAME.empty-reply" || {
    echo "WaitMainQueueEmpty failed for $1 (exit status $?)"
    error_exit 1
}
content_check --output-results 'mainqueue empty' "$RSYSLOG_DYNNAME.empty-reply"
shutdown_when_empty
wait_shutdown "" 10
if [ "$1" = safe ]; then
    content_check "+iQueueSize:2:1:$restored_size:" "$SPOOL_DIR"/dq.bad.*/dq.qi
fi
export EXPECTED='00000000'
cmp_exact
exit_test
