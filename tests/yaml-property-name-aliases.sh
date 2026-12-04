#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML twin of property-name-aliases.sh: the same list template, using
# historic property name aliases, mixed-case names, "!"/"$!" JSON
# references, pri-text and date.inUTC, is defined in YAML instead of
# RainerScript. This checks that the YAML frontend resolves the names the
# same way.
# Oracle: two fixed RFC 5424 messages produce two exact output lines.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")

if $msg contains "probe" then {
	set $!k = "v";
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: list
    elements:
      - property: {name: "pri-text"}
      - constant: {value: " "}
      - property: {name: "timereported", dateformat: rfc3339}
      - constant: {value: "="}
      - property: {name: "TIMESTAMP", dateformat: rfc3339}
      - constant: {value: " utc="}
      - property: {name: "timestamp", dateformat: rfc3339, date.inUTC: "on"}
      - constant: {value: " "}
      - property: {name: "source"}
      - constant: {value: "="}
      - property: {name: "hostname"}
      - constant: {value: " "}
      - property: {name: "syslogpriority"}
      - constant: {value: "="}
      - property: {name: "syslogseverity"}
      - constant: {value: " "}
      - property: {name: "syslogpriority-text"}
      - constant: {value: "="}
      - property: {name: "syslogseverity-text"}
      - constant: {value: " "}
      - property: {name: "!k"}
      - constant: {value: "="}
      - property: {name: "$!k"}
      - constant: {value: " "}
      - property: {name: "$!all-json"}
      - constant: {value: "\n"}
YAMLEOF

startup
injectmsg_literal '<100>1 2003-08-24T05:14:15.000003+02:00 hostA app - - - probe one'
injectmsg_literal '<123>1 2003-08-24T23:30:00.000000-01:00 hostB app - - - probe two'
shutdown_when_empty
wait_shutdown
if [ "$(uname)" = "AIX" ]; then
	FAC12=aso FAC15=caa
else
	FAC12=ntp FAC15=clock
fi
export EXPECTED="${FAC12}.warning 2003-08-24T05:14:15.000003+02:00=2003-08-24T05:14:15.000003+02:00 utc=2003-08-24T03:14:15.000003+00:00 hostA=hostA 4=4 warning=warning v=v { \"k\": \"v\" }
${FAC15}.err 2003-08-24T23:30:00.000000-01:00=2003-08-24T23:30:00.000000-01:00 utc=2003-08-25T00:30:00.000000+00:00 hostB=hostB 3=3 err=err v=v { \"k\": \"v\" }"
cmp_exact
exit_test
