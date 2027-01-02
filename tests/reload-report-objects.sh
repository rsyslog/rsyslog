#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with global(config.reloadOnHUP="report"), once the validation child
# accepted a changed config, rsyslogd loads the changed config inside the
# running daemon as a detached config, compares it object by object with the
# running config and names the changes in the report line. The running config
# is never replaced and message processing continues.
#
# Setup: rr_setup (reload-report-common.sh) with an include fragment that
# starts with template "rrtpl" (revision 1). All modules of the config
# (imdiag, omfile, builtins) can load a second config, so the object-level
# report is available.
#
# Oracle (each step's line is awaited with a bounded wait, rr_wait_count):
#  1. A new ruleset is added: the report names it as a change a later version
#     can apply without restart (ruleset bodies are the first live-reload
#     scope).
#  2. The template changes as well: the report says "restart required" and
#     names the template.
#  3. The fragment is set back to its startup content plus a comment: the
#     files differ from the running config's files, but the resulting config
#     is the same, so the report says there is nothing to apply. (Reports
#     always compare with the running config, not with the previous files.)
# Messages injected between the steps must all arrive (seq_check): the
# in-process load must not disturb the running config.
. ${srcdir:=.}/diag.sh init
. ${srcdir}/reload-report-common.sh

# $1 = template revision; the fragment also adds ruleset "rrnew"
ro_fragment() {
	if [ "$RR_FRONTEND" = "yaml" ]; then
		{
			printf 'templates:\n  - name: rrtpl\n    type: string\n    string: "rev %s\\n"\n' "$1"
			printf 'rulesets:\n  - name: rrnew\n    script: |\n      stop\n'
		} > "$RR_INC"
	else
		{
			printf 'template(name="rrtpl" type="string" string="rev %s\\n")\n' "$1"
			printf 'ruleset(name="rrnew") {\n\tstop\n}\n'
		} > "$RR_INC"
	fi
}

rr_setup report
startup
injectmsg 0 50

ro_fragment 1
issue_HUP
rr_wait_count 'a later version can apply them without restart: ruleset "rrnew" added' "$RR_STARTED" 1
injectmsg 50 50

ro_fragment 2
issue_HUP
rr_wait_count 'restart required: template "rrtpl" changed; without restart in a later version: ruleset "rrnew" added' "$RR_STARTED" 1
injectmsg 100 50

# back to the startup content plus a comment ("#" starts a comment in both
# frontends); the report compares with the running config, not the last file
rr_inc_valid 1
printf '# only a comment\n' >> "$RR_INC"
issue_HUP
rr_wait_count 'configuration files changed, but the resulting configuration is the same; nothing to apply' "$RR_STARTED" 1
injectmsg 150 50

shutdown_when_empty
wait_shutdown
if grep -F 'object-level report not available' "$RR_STARTED"; then
	echo "FAIL: object-level report was not available"
	cat -n "$RR_STARTED"
	error_exit 1
fi
seq_check 0 199
exit_test
