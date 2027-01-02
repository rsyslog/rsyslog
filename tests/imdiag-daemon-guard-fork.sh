#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# imdiag starts its timeoutGuard thread while the configuration is loaded,
# which is before rsyslogd daemonizes. The daemon child does not have that
# thread, but it inherits the guard mutex in whatever state it had at fork().
# This test forces the fork while the guard owns the mutex. The oracle is that
# the daemon still processes messages and terminates properly. A modExit() that
# locks the inherited mutex blocks forever and fails wait_shutdown.
# The marker proves that the fork really happened with the mutex locked.
#
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
platform="$(uname)"
if [ "$platform" != "Linux" ]; then
	echo "platform is \"$platform\" - test requires Linux LD_PRELOAD support"
	skip_test
fi
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
skip_TSAN

export NUMMESSAGES=3
export RSYSLOG_TEST_FORK_LOCK_MARKER="$(pwd)/${RSYSLOG_DYNNAME}.forked-with-lock"
export RSYSLOG_PRELOAD=.libs/liboverride_fork_guard_lock.so
export RSTB_DAEMONIZE="YES"

generate_conf
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
check_file_exists "$RSYSLOG_TEST_FORK_LOCK_MARKER"
injectmsg
shutdown_when_empty
wait_shutdown
seq_check
exit_test
