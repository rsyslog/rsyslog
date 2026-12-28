#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A non-file metadata path fails after cipher setup. The diagnostic proves
# that the failure path ran and that rsyslogd still stops in an orderly way.
# omfile-gcry-invalid-info-vg.sh runs the same under Valgrind, which checks that
# nothing is lost. yaml-omfile-gcry-invalid-info.sh uses the YAML frontend.
. ${srcdir:=.}/diag.sh init
mkdir "$RSYSLOG_DYNNAME.data.encinfo" || error_exit 1
generate_conf
add_conf '
global(processInternalMessages="on")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_DYNNAME'.internal.log")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
rulesets:
  - name: rs
    actions:
      - type: omfile
        file: "$RSYSLOG_DYNNAME.data"
        cry.provider: gcry
        cry.key: "1234567890123456"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
ruleset(name="rs") {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.data"
           cry.provider="gcry" cry.key="1234567890123456")
}
'
fi
add_conf '
if $msg contains "msgnum:" then
    call rs
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
content_check "cannot open .encinfo" "$RSYSLOG_DYNNAME.internal.log"
exit_test
