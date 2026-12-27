#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# If the configured networkNamespace does not exist, omfwd must not set up the
# TCP connection. Oracle: the error message of the failed namespace switch,
# which rsyslogd writes through its own queue to the output file; it proves
# that the configured namespace was looked up before the connection was made.
# No namespace is created, so the test needs no privileges.
# OMFWD_MISSING_NS_YAML=1 configures the action through the YAML frontend
# (used by yaml-omfwd-tcp-missing-namespace.sh).
. ${srcdir:=.}/diag.sh init
grep -q '^#define HAVE_SETNS 1' ../config.h || skip_test
generate_conf
add_conf '
global(processInternalMessages="on")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
if [ "${OMFWD_MISSING_NS_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
rulesets:
  - name: fwd
    actions:
      - type: omfwd
        target: "127.0.0.1"
        port: "9"
        protocol: tcp
        networkNamespace: "$RSYSLOG_DYNNAME"
        action.resumeRetryCount: "0"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call fwd
'
else
	add_conf '
if $msg contains "msgnum:" then action(type="omfwd" protocol="tcp"
    target="127.0.0.1" port="9" networkNamespace="'$RSYSLOG_DYNNAME'"
    action.resumeRetryCount="0")
'
fi
startup
injectmsg 0 1
wait_content "could not open namespace '$RSYSLOG_DYNNAME'" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
exit_test
