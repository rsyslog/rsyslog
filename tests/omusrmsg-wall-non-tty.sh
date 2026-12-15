#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that omusrmsg writes to terminals only. The names it opens below /dev
# come from the login database (utmp, or logind's session TTY), and a local
# user can make such a name lead somewhere else: logind records a path that
# the user may later point elsewhere, and a utmp record may contain "../".
# The helper script adds three login records for the user of the action:
# - "shm/<dir>/sample", where /dev/shm/<dir>/sample is a symlink to a regular
#   file (the shape of the logind alias in GHSA-2vfx-pj53-8x2c),
# - "../tmp/<file2>", a regular file reached through "..",
# - a pty that the helper holds open.
# Pass: the message arrives on the pty (so login records are still read and
# terminals are still served) and both regular files have their original
# content after rsyslogd has shut down. Fail: a file has changed, or nothing
# arrives on the pty.
# The helper runs in the background and keeps all records until this script
# stops it at exit, which is after rsyslogd has terminated. So no record can be
# missed, and the action is done with all records when the files are
# compared. The two waits bound helper readiness and delivery to the pty; no
# result depends on elapsed time.
# The records go to the system's utmp file and are marked as logged out when
# the helper exits. This needs root and Linux with glibc. The test is skipped
# where logind provides the terminal names, because utmp is not read then; the
# check under test is in the sink shared by both branches.
if [ "$(uname)" != "Linux" ] || [ "$EUID" -ne 0 ]; then
	echo "adding utmp login records needs root on Linux - skipping test"
	exit 77
fi
. ${srcdir:=.}/diag.sh init
check_command_available python3
if grep -q '^#define HAVE_LIBSYSTEMD 1$' ../config.h && [ -d /run/systemd/system ]; then
	echo "booted with systemd: omusrmsg asks logind and does not read utmp - skipping test"
	skip_test
fi
if [ ! -d /dev/shm ] || [ ! -w /dev/shm ]; then
	echo "no writable /dev/shm - skipping test"
	skip_test
fi

helper_pid=
target=
target2=
linkdir=
cleanup_helper() {
	if [ -n "$helper_pid" ]; then
		kill "$helper_pid" 2>/dev/null || true
		wait "$helper_pid" 2>/dev/null || true
		helper_pid=
	fi
	rm -f "$target" "$target2"
	if [ -n "$linkdir" ]; then
		rm -rf "$linkdir"
	fi
}
trap cleanup_helper EXIT

# ut_line holds 32 characters, so both names need short paths
export EXPECTED="content that omusrmsg must not overwrite"
target=$(mktemp /tmp/rstb-wall.XXXXXX) || error_exit 1
target2=$(mktemp /tmp/rstb-wal2.XXXXXX) || error_exit 1
printf '%s\n' "$EXPECTED" > "$target"
printf '%s\n' "$EXPECTED" > "$target2"
linkdir=$(mktemp -d /dev/shm/rstb.XXXXXX) || error_exit 1
ln -s "$target" "$linkdir/sample"

python3 "$srcdir/omusrmsg-wall-non-tty.py" rstbwall "msgnum:00000000:" \
	"$RSYSLOG_DYNNAME.ready" "$RSYSLOG_DYNNAME.seen" \
	"${linkdir#/dev/}/sample" "../${target2#/}" > "$RSYSLOG_DYNNAME.helper.log" 2>&1 &
helper_pid=$!
wait_file_exists_for_process "$RSYSLOG_DYNNAME.ready" "$helper_pid" "$TB_TIMEOUT_STARTSTOP" \
	"login record helper" "$RSYSLOG_DYNNAME.helper.log"
if grep -q '^skip' "$RSYSLOG_DYNNAME.ready"; then
	cat "$RSYSLOG_DYNNAME.ready"
	skip_test
fi

generate_conf
add_conf '
template(name="outfmt" type="string" string="%msg%\n")
:msg, contains, "msgnum:" action(type="omusrmsg" users="rstbwall" template="outfmt")
'
startup
injectmsg 0 1
wait_file_exists_for_process "$RSYSLOG_DYNNAME.seen" "$helper_pid" "$TB_TIMEOUT_STARTSTOP" \
	"message on the pty" "$RSYSLOG_DYNNAME.helper.log"
shutdown_when_empty
wait_shutdown
cmp_exact "$target"
cmp_exact "$target2"
exit_test
