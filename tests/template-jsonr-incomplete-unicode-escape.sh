#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that the jsonr and jsonfr property formats keep a backslash-u only
# when four hex digits follow it, and escape the backslash otherwise (for
# example in "CORP\ursula" or "C:\users"). Each rendered line must parse as
# JSON and decode to the exact injected text, with the complete escapes
# (\u00e4, \n) decoded; the test fails on a parse error or any other value.
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
template(name="outfmt" type="string"
	string="{%msg:::jsonfr%,\"jsonr\":\"%msg:::jsonr%\"}\n")

local4.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'

startup
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host app - - - logon failure for CORP\ursula from C:\users'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host app - - - complete a\u00e4b\u00C4c\nd'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host app - - - nonhex \u12g4 \u 12 short \u123'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host app - - - bare \u'
shutdown_when_empty
wait_shutdown

"$PYTHON" - "$RSYSLOG_OUT_LOG" <<'PY'
import io
import json
import sys

expected = sorted([
    u"logon failure for CORP\\ursula from C:\\users",
    u"complete a\u00e4b\u00c4c\nd",
    u"nonhex \\u12g4 \\u 12 short \\u123",
    u"bare \\u",
])
actual = []
with io.open(sys.argv[1], encoding="utf-8") as stream:
    for line in stream.read().splitlines():
        try:
            record = json.loads(line)
        except ValueError as error:
            sys.exit("invalid JSON generated: %s; line=%s" % (error, line))
        if record["jsonr"] != record["msg"]:
            sys.exit("jsonr and jsonfr differ: %r" % record)
        actual.append(record["msg"])
if sorted(actual) != expected:
    sys.exit("invalid response generated: %r, expected %r" % (sorted(actual), expected))
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi
exit_test
