#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This covers a synchronous "call" to a ruleset whose first statement is
# removed by the script optimizer after the call statement was resolved.
# Rulesets are optimized in definition order, default ruleset first, so each
# caller below is resolved while its callee still has its unoptimized root:
# "disabled" starts with an action that is switched off, "late" with a NOP.
# The call must run the callee's optimized root; it used to keep a pointer to
# the first statement from before the optimization.
# Each callee writes its own file; the test passes if both files hold the
# complete message sequence.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="list") {
	property(name="msg" field.delimiter="58" field.number="2")
	constant(value="\n")
}

if $msg contains "msgnum" then {
	call disabled
	call early
}

ruleset(name="disabled") {
	action(type="omfile" file="/dev/null" config.enabled="off")
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}

ruleset(name="early") {
	call late
}

ruleset(name="late") {
	continue
	action(type="omfile" file=`echo $RSYSLOG2_OUT_LOG` template="outfmt")
}
'
startup
injectmsg 0 5000
shutdown_when_empty
wait_shutdown
seq_check 0 4999
seq_check2 0 4999
exit_test
