#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A foreground Valgrind child can outlive the daemon PID file. Exercise the
# actual launch and wait helpers with a shell stand-in so exit status and the
# main-return marker can disagree deterministically. The parent does not wait
# until the child confirms PID removal. The normal test timeout only bounds
# an abandoned FIFO wait. No real Valgrind installation required.
. ${srcdir:=.}/diag.sh init
unset USE_VALGRIND
generate_conf
generate_conf 2
mkfifo "$RSYSLOG_PIDBASE.pid.gate" "${RSYSLOG_PIDBASE}2.pid.gate" || error_exit 1

# exec keeps the PID of the background command launched by diag.sh.
valgrind() {
	exec bash "$RSYSLOG_DYNNAME.vg-child" "${fixture_status:-0}" "${fixture_marker:-ok}" "$TB_TEST_TIMEOUT" "$@"
}

cat > "$RSYSLOG_DYNNAME.vg-child" <<'CHILD'
result=$1
mode=$2
limit=$3
shift 3
for arg in "$@"; do
	case "$arg" in -i*) pidfile=${arg#-i} ;; esac
done
case "$pidfile" in
	"$RSYSLOG_PIDBASE.pid") marker=$RSTB_PROPER_TERMINATION_FILE ;;
	"${RSYSLOG_PIDBASE}2.pid") marker=$RSTB_PROPER_TERMINATION_FILE2 ;;
	*) exit 90 ;;
esac
finish() {
	rm -f "$pidfile" || exit 91
	local pid=$$
	if [ "$mode" = wrong ]; then pid=0; fi
	if [ "$mode" != missing ]; then
		printf 'status=ok\nphase=main-return\npid=%s\n' "$pid" > "$marker" || exit 92
	fi
	echo removed > "$pidfile.done"
	exit "$result"
}
trap finish TERM
# Wait for the real shutdown helper to send TERM. Bound an abandoned fixture.
exec 3<> "$pidfile.gate"
echo "$$" > "$pidfile"
read -r -t "$limit" _ <&3
exit 93
CHILD

stop_fixture() {
	local file="$RSYSLOG_PIDBASE${1:-}.pid"
	rm -f "$file.done"
	shutdown_immediate "$1"
	wait_file_exists "$file.done"
	check_file_not_exists "$file"
}

# Both instances are active when the first is stopped. Join them in reverse
# order after both PID files have gone, then reuse the primary instance.
startup_vg_waitpid_only
startup_vgthread_waitpid_only 2
stop_fixture
stop_fixture 2
wait_shutdown_vg 2
[ "$RSYSLOGD_EXIT" = 0 ] || error_exit 1
USE_VALGRIND=YES wait_shutdown
[ "$RSYSLOGD_EXIT" = 0 ] || error_exit 1
startup_vg_waitpid_only
check_file_not_exists "$RSYSLOG_PIDBASE.pid.save"
stop_fixture

# Keep synthetic cores out of the shared test directory. Change directory
# in the launching shell so wait still owns the child. The marker is absolute.
test_dir=$PWD
core_dir="$PWD/$RSYSLOG_DYNNAME.vgcores"
mkdir "$core_dir" || error_exit 1
cd "$core_dir" || error_exit 1
: > "vgcore.$$" || error_exit 1
USE_VALGRIND=YES-NOLEAK wait_shutdown
[ "$RSYSLOGD_EXIT" = 0 ] || error_exit 1
check_file_exists "vgcore.$$"
cd "$test_dir" || error_exit 1

# Override only the failure reporter, in the same subshell that launched
# this particular child. A failed wait cannot stand in for the expected code.
expect_failure() (
	local fixture_status="$1" fixture_marker="$2"
	unset RSYSLOGD_EXIT
	startup_vg_waitpid_only
	stop_fixture
	case "${3:-}" in
		kill-expected) export RSTB_EXPECT_NO_PROPER_TERMINATION=YES ;;
		own-core)
			cd "$core_dir" || exit 1
			: > "vgcore.$RSTB_VG_CHILD_PID" || exit 1
			;;
	esac
	error_exit() {
		[ "$1" = 1 ] && [ "${RSYSLOGD_EXIT:-}" = "$fixture_status" ] || exit 1
		exit 0
	}
	wait_shutdown_vg
	exit 1
)
expect_failure 10 ok || error_exit 1
expect_failure 3 ok || error_exit 1
expect_failure 0 missing || error_exit 1
expect_failure 0 wrong || error_exit 1
expect_failure 0 ok kill-expected || error_exit 1
expect_failure 0 ok own-core || error_exit 1

startup_vg_waitpid_only
. "$srcdir/diag.sh" kill-immediate
wait_shutdown_vg
[ "$RSYSLOGD_EXIT" = 137 ] || error_exit 1
exit_test
