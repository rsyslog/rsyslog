#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Validate mmjsontransform policyWatch in yaml-only mode.
#
# Setup: one imtcp input, mmjsontransform with policyWatch="on" and an omfile
# that writes the transformed JSON, one line per message.
# Stimulus: one message under the initial policy, then the policy file is
# rewritten in place and later replaced by rename; after each change a probe
# message is sent.
# Oracle: every output line is checked when it arrives and the output file is
# never truncated. The watch reload is asynchronous and only visible in debug
# output, so a probe may still be answered under the previous policy. Only
# that exact previous-policy result permits a resend (bounded by
# TB_TEST_TIMEOUT); any other line, a malformed line or an extra line fails
# the test at once. After shutdown the file must hold exactly one line per
# message sent.

. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify

# port is assigned by diag.sh from listenPortFileName
POLICY_FILE="$(pwd)/${RSYSLOG_DYNNAME}.policy.yaml"
export POLICY_FILE
POLICY_TMP="$(pwd)/${RSYSLOG_DYNNAME}.policy.tmp.yaml"
export POLICY_TMP

cat > "$POLICY_FILE" <<'YAML'
version: 1
mode: flatten
map:
  rename:
    "usr": "user.name"
    "ctx.old": "ctx.new"
YAML

generate_conf --yaml-only
add_yaml_conf 'modules:'
add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
add_yaml_conf '  - load: "../plugins/mmjsontransform/.libs/mmjsontransform"'
add_yaml_conf ''
add_yaml_conf 'templates:'
add_yaml_conf '  - name: outfmt'
add_yaml_conf '    type: string'
add_yaml_conf '    string: "%$!output%\n"'
add_yaml_conf ''
add_yaml_conf 'inputs:'
add_yaml_conf '  - type: imtcp'
add_yaml_conf '    address: "127.0.0.1"'
add_yaml_conf '    port: "0"'
add_yaml_conf '    listenPortFileName: "'${RSYSLOG_DYNNAME}'.tcpflood_port"'
add_yaml_conf '    ruleset: main'
add_yaml_conf ''
add_yaml_conf 'rulesets:'
add_yaml_conf '  - name: main'
add_yaml_conf '    script: |'
add_yaml_conf '      set $.ret = parse_json($msg, "\$!input");'
add_yaml_conf '      action(type="mmjsontransform" policy="'${POLICY_FILE}'" policyWatch="on" policyWatchDebounce="200ms" input="$!input" output="$!output")'
add_yaml_conf '      action(type="omfile" file="'${RSYSLOG_OUT_LOG}'" template="outfmt")'

# $1 file, $2 number of lines the file must hold, $3 expected JSON of the
# last line, $4 JSON the previous policy would produce (may be empty)
# returns 0 if the last line is the expected result, 2 if it is the
# previous-policy result, 1 on any other content or line count
check_json() {
python3 - "$1" "$2" "$3" "$4" <<'PY'
import json
import sys

path = sys.argv[1]
nlines = int(sys.argv[2])
expected = json.loads(sys.argv[3])
previous = json.loads(sys.argv[4]) if sys.argv[4] else None

with open(path, "r", encoding="utf-8") as fh:
    lines = [line.strip() for line in fh if line.strip()]

if len(lines) != nlines:
    print("expected", nlines, "JSON lines, got", len(lines))
    sys.exit(1)

try:
    obj = json.loads(lines[-1])
except ValueError as err:
    print("malformed output line:", lines[-1], err)
    sys.exit(1)
if obj == expected:
    sys.exit(0)
if previous is not None and obj == previous:
    sys.exit(2)
print("unexpected output:", obj)
sys.exit(1)
PY
}

# A successful watch reload (inotify event, debounce, reload) is asynchronous
# and only reported in debug output. So resend the probe message until the
# new policy is in effect. A resend is permitted only if the probe was
# answered exactly as the previous policy would ($3); anything else is a
# failure. A reload that never happens fails after the testbench timeout.
# $1 message, $2 expected result, $3 result under the previous policy
send_until_json() {
	local deadline=$(( $(date +%s) + TB_TEST_TIMEOUT ))
	local rc
	while :; do
		tcpflood -Ttcp -m1 -M "$1"
		msgs_sent=$((msgs_sent + 1))
		wait_file_lines "$RSYSLOG_OUT_LOG" "$msgs_sent" 100
		check_json "$RSYSLOG_OUT_LOG" "$msgs_sent" "$2" "$3"
		rc=$?
		if [ "$rc" -eq 0 ]; then
			return 0
		fi
		if [ "$rc" -ne 2 ]; then
			echo "FAIL: output is neither the new nor the previous policy result"
			cat "$RSYSLOG_OUT_LOG"
			error_exit 1
		fi
		if [ "$(date +%s)" -ge "$deadline" ]; then
			echo "FAIL: new policy not in effect after $TB_TEST_TIMEOUT seconds"
			cat "$RSYSLOG_OUT_LOG"
			error_exit 1
		fi
		./msleep 500
	done
}

startup

./msleep 1000

tcpflood -Ttcp -m1 -M '"<166>Mar 10 01:00:00 host app: { \"usr\": \"alice\", \"ctx\": { \"old\": 1 } }"'
msgs_sent=1
wait_file_lines "$RSYSLOG_OUT_LOG" "$msgs_sent" 100
check_json "$RSYSLOG_OUT_LOG" "$msgs_sent" '{"user.name":"alice","ctx.new":1}' ''
if [ $? -ne 0 ]; then error_exit 1; fi

cat > "$POLICY_FILE" <<'YAML'
version: 1
mode: unflatten
map:
  rename:
    "usr": "actor.name"
    "ctx.old": "ctx.after"
YAML
./msleep 1000

send_until_json '"<166>Mar 10 01:00:00 host app: { \"usr\": \"bob\", \"ctx\": { \"old\": 2 }, \"debug\": true }"' \
	'{"actor":{"name":"bob"},"ctx":{"after":2},"debug":true}' \
	'{"user.name":"bob","ctx.new":2,"debug":true}'

cat > "$POLICY_TMP" <<'YAML'
version: 1
mode: flatten
map:
  rename:
    "usr": "user.name"
    "ctx.old": "ctx.new"
YAML
mv -f "$POLICY_TMP" "$POLICY_FILE"
./msleep 1000

send_until_json '"<166>Mar 10 01:00:00 host app: { \"usr\": \"carol\", \"ctx\": { \"old\": 3 } }"' \
	'{"user.name":"carol","ctx.new":3}' \
	'{"actor":{"name":"carol"},"ctx":{"after":3}}'

shutdown_when_empty
wait_shutdown

# a late duplicate or stray record would show up as an extra line
content_count_check --regex '^' "$msgs_sent"

rm -f "$POLICY_FILE" "$POLICY_TMP"
exit_test
