#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Checks how the colon-separated module search path (-M) is processed.
# Behavior under test: directories are tried in order until the module loads;
# empty entries and directories that do not exist are skipped; a missing module
# produces one error that mentions every directory that was tried.
# Oracle: "rsyslogd -C -N1" must succeed when the module is found in a later
# directory (case 1) and must fail with "could not load module" and every
# attempted directory in the message when it is found nowhere (case 2; the
# message names the first core module that cannot be found).
# Both runs are configuration checks only, so there is nothing to wait for.
# added 2026-11-28 by Rainer Gerhards with the help of AI-Agents: Claude
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
module(load="omstdout")
*.* /dev/null
'

# case 1: leading empty entry, a bogus directory, the real plugin directory
# (spelled with a trailing slash), the runtime directory and a trailing empty
# entry. omstdout lives in the plugin directory only; the testbench otherwise loads
# plugins by relative path, so the search path is what finds it here.
../tools/rsyslogd -C -N1 -f"${TESTCONF_NM}.conf" \
	-M":/rsyslog-nonexistent-dir-1:../plugins/omstdout/.libs/:${RSYSLOG_MODDIR}:" >"${RSYSLOG_DYNNAME}.case1.log" 2>&1
if [ $? -ne 0 ]; then
	echo "module not found although a later search directory contains it"
	cat "${RSYSLOG_DYNNAME}.case1.log"
	error_exit 1
fi

# case 2: only bogus directories; the first module the core needs (lmnet) cannot
# be found, so startup fails and reports every directory that was tried
../tools/rsyslogd -C -N1 -f"${TESTCONF_NM}.conf" \
	-M"/rsyslog-nonexistent-dir-1:/rsyslog-nonexistent-dir-2/" >"${RSYSLOG_DYNNAME}.case2.log" 2>&1
if [ $? -eq 0 ]; then
	echo "config check unexpectedly succeeded without a usable module directory"
	cat "${RSYSLOG_DYNNAME}.case2.log"
	error_exit 1
fi
content_check "could not load module" "${RSYSLOG_DYNNAME}.case2.log"
content_check "/rsyslog-nonexistent-dir-1/lmnet.so" "${RSYSLOG_DYNNAME}.case2.log"
content_check "/rsyslog-nonexistent-dir-2/lmnet.so" "${RSYSLOG_DYNNAME}.case2.log"

exit_test
