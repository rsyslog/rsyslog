#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: replacing a stored PROCID or MSGID with a value exactly one
# byte longer must reallocate the string buffer. rsCStrSetSzStr() only grew
# the buffer when the new length exceeded the buffer size, so a value of
# length == old length + 1 filled the buffer completely and cstrFinalize()
# wrote the terminating NUL one byte past the allocation.
# Stimulus: an RFC 5424 message with PROCID "1234" and MSGID "abcd"; the
# mmexternal helper replies with "12345" and "abcde".
# Oracle: rsyslogd does not abort (an ASan build reports the heap overflow on
# the unfixed code) and the output carries the new values.
# MMEXTERNAL_SETPROP_YAML=1 configures the action through the YAML frontend
# (used by yaml-mmexternal-set-prop-longer.sh).
. ${srcdir:=.}/diag.sh init
generate_conf
if [ "${MMEXTERNAL_SETPROP_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/mmexternal/.libs/mmexternal"
rulesets:
  - name: setprops
    actions:
      - type: mmexternal
        binary: "$srcdir/testsuites/mmexternal-longer-prop-bin.sh"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../plugins/mmexternal/.libs/mmexternal")
ruleset(name="setprops") {
	action(type="mmexternal" binary="'$srcdir'/testsuites/mmexternal-longer-prop-bin.sh")
}
'
fi
add_conf '
template(name="outfmt" type="string" string="%procid%|%msgid%|%msg%\n")
if $msg contains "longer" then {
	call setprops
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
'
startup
injectmsg literal "<134>1 2026-06-01T00:00:00Z host app 1234 abcd - longer"
shutdown_when_empty
wait_shutdown
content_check "12345|abcde|longer"
exit_test
