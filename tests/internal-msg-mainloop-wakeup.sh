#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# An internal message that a worker thread logs just before the main loop goes
# to sleep must be processed at once. It used to wait until something else woke
# the main loop, at worst for the 10 minutes of the default janitorInterval.
# The override_pselect_delay.c preload waits one second before each pselect() of
# the main thread. The startup message of rsyslogd is processed right before
# that. The first filter evaluates it in the queue worker, and its regex does
# not compile. So the error is always logged while the main thread is awake
# but no longer looks for messages. No other message follows.
# It also keeps the new input thread of imdiag from setting its signal mask for
# four seconds. Such a thread must not take the signal for the main thread.
# Oracle: the error reaches the output file within 60 seconds. This is far more
# than the delays of the preload and far less than the janitor interval; without
# the fix the message does not arrive in this time.
# Skipped with sanitizers: the preload would be loaded before their runtime.
. ${srcdir:=.}/diag.sh init
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
skip_TSAN "LD_PRELOAD conflicts with the pselect interceptor"
generate_conf
add_conf '
global(processInternalMessages="on")
:msg, ereregex, "wakeup(" stop
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
export RSYSLOG_PRELOAD=.libs/liboverride_pselect_delay.so
startup
unset RSYSLOG_PRELOAD
TB_TEST_TIMEOUT=60
wait_content "Error in regular expression" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
exit_test
