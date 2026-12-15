#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Shared oracle for the config-load-twice tests (repeatable config load,
# milestone M2 of the config reload work).
#
# load_twice_check <config file> runs a config check (-N1) with the
# developer switch RSYSLOG_DEV_LOAD_TWICE, which makes rsyslogd load the same
# config a second time in the same process. It fails the test unless
#  - both loads return the same result code,
#  - both loads print the same config summary (rulesets, actions,
#    templates, modules, parsers), and
#  - both loads emit exactly the same messages,
#  - the second load, which is detached like a config reload, leaves the
#    process-wide state unchanged (hostname, debug and limit settings,
#    published statistics objects), and
#  - the second config can be discarded again.
# Any state that a load leaves behind and that changes the next load (stale
# handlers, module lists, global() parameters, ...) shows up as a difference.
load_twice_check() {
	local cfg="$1"
	local log="${RSYSLOG_DYNNAME}.load-twice.log"
	RSYSLOG_DEV_LOAD_TWICE=1 ../tools/rsyslogd -C -N1 -M"${RSYSLOG_MODDIR}" -f"${cfg}" >"${log}" 2>&1
	echo "rsyslogd exit code: $?"
	cat "${log}"

	if ! grep -q 'rsyslogd: dev: second load result' "${log}"; then
		echo "FAIL: second load did not run"
		error_exit 1
	fi
	local r1 r2
	r1=$(sed -n 's/^rsyslogd: dev: first load result \(-\{0,1\}[0-9]*\),.*/\1/p' "${log}")
	r2=$(sed -n 's/^rsyslogd: dev: second load result \(-\{0,1\}[0-9]*\)$/\1/p' "${log}")
	if [ -z "$r1" ] || [ "$r1" != "$r2" ]; then
		echo "FAIL: load results differ: first '$r1', second '$r2'"
		error_exit 1
	fi
	local s1 s2
	s1=$(sed -n 's/^rsyslogd: dev: first load: \(rulesets=.*\)/\1/p' "${log}")
	s2=$(sed -n 's/^rsyslogd: dev: second load: \(rulesets=.*\)/\1/p' "${log}")
	if [ -z "$s1" ] || [ "$s1" != "$s2" ]; then
		echo "FAIL: config summaries differ: first '$s1', second '$s2'"
		error_exit 1
	fi
	# the second load is detached (as a config reload does it): it must not
	# change process-wide state, and it must be freed again without error
	if ! grep -q '^rsyslogd: dev: process state unchanged by second load$' "${log}"; then
		echo "FAIL: the detached second load changed process-wide state"
		error_exit 1
	fi
	if ! grep -q '^rsyslogd: dev: second load discarded: 0$' "${log}"; then
		echo "FAIL: the detached second load could not be discarded"
		error_exit 1
	fi
	# messages of each load: everything between the markers, without the
	# version banner, the dev lines and the end-of-run line
	awk '/^rsyslogd: dev: first load: /{exit} !/^rsyslogd: (version |NOTE: RSYSLOG_DEBUG)/ {print}' "${log}" \
		>"${RSYSLOG_DYNNAME}.msgs1"
	awk '/^rsyslogd: dev: second load result/{exit} f {print} /second load begins$/{f=1}' "${log}" \
		>"${RSYSLOG_DYNNAME}.msgs2"
	if ! cmp -s "${RSYSLOG_DYNNAME}.msgs1" "${RSYSLOG_DYNNAME}.msgs2"; then
		echo "FAIL: the two loads emitted different messages:"
		diff "${RSYSLOG_DYNNAME}.msgs1" "${RSYSLOG_DYNNAME}.msgs2"
		error_exit 1
	fi
}
