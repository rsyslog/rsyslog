#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that omusrmsg does not write C1 control characters to a terminal.
# Terminals act on U+0080..U+009F like on ESC sequences (U+009B is CSI), but
# the control character escaping done on reception covers C0 controls only.
#
# A helper logs a test user in on a pty via a utmp record and records what
# rsyslogd writes there. The test passes if C1 controls arrive as '?', both
# UTF-8 encoded and as bare bytes outside of a UTF-8 sequence, while other
# UTF-8 text with trail bytes in the same range arrives unchanged. Without
# the masking in omusrmsg the first two checks fail.
#
# Needs root and writes the system utmp file, so this is a root test. With
# systemd running, omusrmsg takes sessions from logind instead of utmp, which
# we cannot provide; the test is skipped then. The helper is the only
# synchronization: its ready file is written after the utmp record exists,
# and it exits when it saw the last message or after TB_TEST_TIMEOUT seconds.
# It removes the utmp record when it exits, also when we stop it on error.
if [ "$EUID" -ne 0 ]; then
    exit 77 # Not root, skip this test
fi
. ${srcdir:=.}/diag.sh init
check_command_available python3
if [ "$(uname)" != "Linux" ]; then
    echo "helper needs glibc utmp and Linux ptys - skipping test"
    exit 77
fi
if [ -d /run/systemd/system ]; then
    echo "systemd is running, sessions do not come from utmp - skipping test"
    exit 77
fi

TTY_USER="tbuser$$"
generate_conf
add_conf '
if $syslogtag == "tag:" then {
	action(type="omusrmsg" users="'$TTY_USER'")
}
'

python3 $srcdir/omusrmsg-tty-session.py $TTY_USER $RSYSLOG_DYNNAME.tty-ready \
    $RSYSLOG_DYNNAME.tty-capture "end-of-test" $TB_TEST_TIMEOUT &
TTY_SESSION_PID=$!
test_error_exit_handler() {
    kill $TTY_SESSION_PID 2> /dev/null
}
wait_file_exists_for_process $RSYSLOG_DYNNAME.tty-ready $TTY_SESSION_PID \
    $TB_TIMEOUT_STARTSTOP "tty session helper"
if grep -q '^skip' $RSYSLOG_DYNNAME.tty-ready; then
    cat $RSYSLOG_DYNNAME.tty-ready
    skip_test
fi

# The sequences are CSI 0 m (reset attributes), so they are harmless should
# they ever show up on a real terminal. Octal: U+009B is \302\233, E-acute
# \303\211, the euro sign \342\202\254.
{
    printf '<13>Mar 10 01:00:00 host tag: utf8 [\302\2330m] [\302\2000m] [\302\2370m]\n'
    printf '<13>Mar 10 01:00:00 host tag: bare [\2330m] overlong [\300\2330m] [\340\202\2330m]\n'
    printf '<13>Mar 10 01:00:00 host tag: text [\303\211] [\342\202\254] [\302\240]\n'
    printf '<13>Mar 10 01:00:00 host tag: end-of-test\n'
} > $RSYSLOG_DYNNAME.input
startup
injectmsg_file $RSYSLOG_DYNNAME.input
wait $TTY_SESSION_PID
TTY_SESSION_STATUS=$?
shutdown_when_empty
wait_shutdown
if [ $TTY_SESSION_STATUS -ne 0 ]; then
    echo "FAIL: messages did not arrive on the test user's terminal"
    cat -n $RSYSLOG_DYNNAME.tty-capture
    error_exit 1
fi

content_check 'tag: utf8 [??0m] [??0m] [??0m]' $RSYSLOG_DYNNAME.tty-capture
content_check 'tag: bare [?0m] overlong [\xc0?0m] [\xe0??0m]' $RSYSLOG_DYNNAME.tty-capture
content_check 'tag: text [\xc3\x89] [\xe2\x82\xac] [\xc2\xa0]' $RSYSLOG_DYNNAME.tty-capture
exit_test
