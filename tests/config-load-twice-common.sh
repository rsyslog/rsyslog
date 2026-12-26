#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Shared helpers for the repeatable config load tests (milestone M2 of the
# config reload work).
#
# dev_reload_run <config file> <reloads> [<reload config file>] runs a config
# check (-N1) with the developer switch RSYSLOG_DEV_LOAD_TWICE=<reloads>:
# after the first load, rsyslogd loads the config <reloads> more times in the
# same process, each time detached (as a config reload does it) and freed
# again. With a third argument, these reloads read that file instead. The
# output goes to ${LT_LOG}. RSYSLOG_DEV_DESCRIBE=1 adds the canonical
# per-object description of every load and its comparison with the first
# load (config reload report, M2.6). The run is marked as a config reload
# check child (RSYSLOG_RELOAD_PREFLIGHT_CHILD), so that, like that child, it
# leaves the live files of the rsyslogd the test starts next alone (the
# operatingStateFile, debug.logFile).
#
# All files of these helpers live in their own directory ${LT_DIR}, so that
# tests which collect "${RSYSLOG_DYNNAME}.*.log" files do not pick them up
# when the testbench runs the check for every rsyslogd start.
LT_DIR="${RSYSLOG_DYNNAME}.load-twice.d"
LT_LOG="${LT_DIR}/run.log"
mkdir -p "${LT_DIR}"
dev_reload_run() {
	local cfg="$1"
	local n="$2"
	local log="${LT_LOG}"
	if [ -n "$3" ]; then
		RSYSLOG_DEV_DESCRIBE=1 RSYSLOG_DEV_LOAD_TWICE="$n" RSYSLOG_DEV_RELOAD_CONF="$3" RSYSLOG_RELOAD_PREFLIGHT_CHILD=1 \
			../tools/rsyslogd -C -N1 -M"${RSYSLOG_MODDIR}" -f"${cfg}" >"${log}" 2>&1
	else
		RSYSLOG_DEV_DESCRIBE=1 RSYSLOG_DEV_LOAD_TWICE="$n" RSYSLOG_RELOAD_PREFLIGHT_CHILD=1 \
			../tools/rsyslogd -C -N1 -M"${RSYSLOG_MODDIR}" -f"${cfg}" >"${log}" 2>&1
	fi
	echo "rsyslogd exit code: $?"
	cat "${log}"
	if ! grep -q "^rsyslogd: dev: reload $n discarded: " "${log}"; then
		echo "FAIL: reload $n did not run to its end"
		error_exit 1
	fi
}

# dev_reload_msgs <i> <out file> writes the messages reload <i> emitted
dev_reload_msgs() {
	awk -v b="rsyslogd: dev: reload $1 begins" -v e="^rsyslogd: dev: reload $1 result" \
		'$0 ~ e {exit} f {print} $0 == b {f=1}' "${LT_LOG}" >"$2"
}

# dev_reload_check_detached <i>: reload <i> left the process-wide state alone
# (hostname, debug and limit settings, published statistics objects) and
# was freed again without error
dev_reload_check_detached() {
	local log="${LT_LOG}"
	if ! grep -q "^rsyslogd: dev: reload $1 left process state unchanged$" "${log}"; then
		echo "FAIL: the detached reload $1 changed process-wide state"
		error_exit 1
	fi
	if ! grep -q "^rsyslogd: dev: reload $1 discarded: 0$" "${log}"; then
		echo "FAIL: the detached reload $1 could not be discarded"
		error_exit 1
	fi
}

# dev_reload_check_actions <log a> <label a> <log b> <label b>: the per-action
# settings (legacy $Action... values among them) that load <label a> printed
# into <log a> and load <label b> printed into <log b> are the same
dev_reload_check_actions() {
	sed -n "s/^rsyslogd: dev: $2: \(action .*\)/\1/p" "$1" >"${LT_DIR}/act.a"
	sed -n "s/^rsyslogd: dev: $4: \(action .*\)/\1/p" "$3" >"${LT_DIR}/act.b"
	if [ ! -s "${LT_DIR}/act.a" ] || ! cmp -s "${LT_DIR}/act.a" "${LT_DIR}/act.b"; then
		echo "FAIL: action settings of $2 and $4 differ (or there are none):"
		diff "${LT_DIR}/act.a" "${LT_DIR}/act.b"
		error_exit 1
	fi
}

# load_twice_check <config file> [<reloads>] loads the same config 1 + <reloads>
# times (default: 3 reloads). It fails the test unless every reload
#  - returns the same result code as the first load,
#  - prints the same config summary (rulesets, actions, templates,
#    modules, parsers) and the same per-action settings,
#  - emits exactly the same messages,
#  - is described completely and compares equal to the first load, object
#    by object (the config reload report must not see changes where there
#    are none),
#  - leaves the process-wide state unchanged and is freed again.
# Any state that a load leaves behind and that changes the next load (stale
# handlers, module lists, global() parameters, legacy $ settings, ...) shows
# up as a difference. Run under ASan/valgrind, the repeated load-and-free
# also finds leaks and use-after-free in the config code.
load_twice_check() {
	dev_reload_run "$1" "${2:-3}"
	load_twice_verify "${2:-3}"
}

# load_twice_verify <reloads>: the checks of load_twice_check on the output
# of a dev_reload_run that already ran
load_twice_verify() {
	local n="$1"
	local log="${LT_LOG}"

	local r1 s1
	r1=$(sed -n 's/^rsyslogd: dev: first load result \(-\{0,1\}[0-9]*\)$/\1/p' "${log}")
	s1=$(sed -n 's/^rsyslogd: dev: first load: \(rulesets=.*\)/\1/p' "${log}")
	if [ -z "$r1" ] || [ -z "$s1" ]; then
		echo "FAIL: first load printed no result or summary"
		error_exit 1
	fi
	# messages of the first load: everything before its summary, without
	# the version banner, the debug note, complaints about RSYSLOG_DEBUG
	# (parsed once per process at startup) and the imdiag module-init note
	# (printed once per process when the module is loaded)
	awk '/^rsyslogd: dev: first load: /{exit}
		!/^rsyslogd: (version |NOTE: RSYSLOG_DEBUG|info: imdiag does )/ && !/ error: invalid debug option / {print}' \
		"${log}" \
		>"${LT_DIR}/msgs0"
	local i ri si
	for i in $(seq 1 "$n"); do
		ri=$(sed -n "s/^rsyslogd: dev: reload $i result \(-\{0,1\}[0-9]*\)$/\1/p" "${log}")
		if [ "$r1" != "$ri" ]; then
			echo "FAIL: load results differ: first '$r1', reload $i '$ri'"
			error_exit 1
		fi
		si=$(sed -n "s/^rsyslogd: dev: reload $i: \(rulesets=.*\)/\1/p" "${log}")
		if [ "$s1" != "$si" ]; then
			echo "FAIL: config summaries differ: first '$s1', reload $i '$si'"
			error_exit 1
		fi
		dev_reload_check_actions "${log}" "first load" "${log}" "reload $i"
		if ! grep -q "^rsyslogd: dev: reload $i: description complete$" "${log}" ||
			! grep -q "^rsyslogd: dev: reload $i: compared: live=0 restart=0: $" "${log}"; then
			echo "FAIL: reload $i is not described completely or does not compare equal to the first load:"
			grep "^rsyslogd: dev: \(first load\|reload $i\): \(description\|compared\)" "${log}"
			error_exit 1
		fi
		dev_reload_check_detached "$i"
		dev_reload_msgs "$i" "${LT_DIR}/msgs$i"
		if ! cmp -s "${LT_DIR}/msgs0" "${LT_DIR}/msgs$i"; then
			echo "FAIL: the first load and reload $i emitted different messages:"
			diff "${LT_DIR}/msgs0" "${LT_DIR}/msgs$i"
			error_exit 1
		fi
	done
}

# testbench_load_twice_check <config file>: used by startup() when
# RSYSLOG_TESTBENCH_LOAD_TWICE=1 (sanitizer lanes): before rsyslogd starts,
# its config must load twice more, detached, with the same result as the
# first time. Configs with a module that cannot be loaded again are only
# checked for a clean refusal.
testbench_load_twice_check() {
	echo "testbench: checking that the config loads repeatedly"
	dev_reload_run "$1" 2
	if grep -q '^rsyslogd: dev: reload 1: module needs a restart: ' "${LT_LOG}"; then
		grep '^rsyslogd: dev: reload 1: module needs a restart: ' "${LT_LOG}"
		dev_reload_check_detached 1
		dev_reload_check_detached 2
		return
	fi
	load_twice_verify 2
}
