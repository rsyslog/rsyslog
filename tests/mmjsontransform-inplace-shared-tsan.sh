#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# $! rewritten in place while an asynchronous action, sharing the message
# by reference (action.copyMsg off), reads it. msgRewriteJSON() holds the
# message mutex, so the reader sees the flat or the transformed tree, never
# a mix of both. The oracle is no ThreadSanitizer report, every record in
# one of the two forms in the shared output, and every record transformed
# in the output written after the transformation.
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
require_plugin mmjsontransform

export NUMMESSAGES="${NUMMESSAGES:-5000}"
TSAN_LOG="$PWD/$RSYSLOG_DYNNAME.tsan"
export TSAN_OPTIONS="${TSAN_OPTIONS:+$TSAN_OPTIONS:}log_path=$TSAN_LOG"
if [[ "$TSAN_OPTIONS" != *"symbolize="* ]]; then
	export TSAN_OPTIONS="$TSAN_OPTIONS:symbolize=0"
fi

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")

main_queue(
	queue.type="FixedArray"
	queue.size="20000"
	queue.workerThreads="4"
	queue.workerThreadMinimumMessages="1"
	queue.dequeueBatchSize="1"
)

input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="rewrite")

template(name="tree" type="string" string="%$!%\n")

ruleset(name="rewrite") {
	set $!n.v = field($msg, 58, 2);
	set $!o.p = "q";
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="tree"
		action.copyMsg="off"
		queue.type="LinkedList" queue.workerThreads="4"
		queue.dequeueBatchSize="1" queue.workerThreadMinimumMessages="1"
		flushOnTXEnd="on")
	action(type="mmjsontransform" input="$!" output="$!" overwriteOnConflict="on")
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="tree")
}
'

dump_tsan_report() {
	if [ -n "${TSAN_REPORT:-}" ] && [ -s "$TSAN_REPORT" ]; then
		printf 'ThreadSanitizer report from rsyslogd:\n'
		cat "$TSAN_REPORT"
	fi
}

startup
TSAN_REPORT="$TSAN_LOG.$(cat "$RSYSLOG_PIDBASE.pid")"
trap dump_tsan_report EXIT
tcpflood -m"$NUMMESSAGES"
shutdown_when_empty
wait_shutdown
if [ -s "$TSAN_REPORT" ]; then
	printf 'ThreadSanitizer report detected\n'
	error_exit 1
fi
python3 - "$RSYSLOG_OUT_LOG" "$RSYSLOG2_OUT_LOG" "$NUMMESSAGES" <<'PY'
import json
import sys

for path, flat_ok in ((sys.argv[1], True), (sys.argv[2], False)):
    seen = []
    for line in open(path, encoding="utf-8"):
        tree = json.loads(line)
        if tree.keys() == {"n", "o"}:
            seen.append(int(tree["n"]["v"]))
        elif flat_ok and tree.keys() == {"n.v", "o.p"}:
            seen.append(int(tree["n.v"]))
        else:
            sys.exit("%s: unexpected tree %s" % (path, line.strip()))
    if sorted(seen) != list(range(int(sys.argv[3]))):
        sys.exit("%s: incomplete sequence" % path)
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi
exit_test
