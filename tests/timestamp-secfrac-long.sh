#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that the fractional second of a received timestamp is rendered as
# decimal digits only, however many digits the sender supplied. The
# precision is kept in one byte, so fractions with more than 255 digits are
# included. date-utc must scale short fractions (.5 is .500000). The test injects RFC 5424 and RFC 3164 messages with such
# fractions and passes if the output is byte-for-byte the expected text.
. ${srcdir:=.}/diag.sh init
export TZ=UTC
generate_conf
add_conf '
template(name="outfmt" type="string"
	 string="%timestamp:::date-rfc3339% %timestamp:::date-subseconds% %timestamp:::date-rfc3339,date-utc%\n")

:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
zeros=$(printf '%0254d' 0)
nines=$(printf '%0248d' 0 | tr 0 9)
injectmsg_literal "<34>1 2026-01-01T00:00:00.${zeros}218Z host app - - - msgnum:1"
injectmsg_literal "<34>1 2026-01-01T00:00:00.${zeros}242Z host app - - - msgnum:2"
injectmsg_literal "<34>1 2026-01-01T00:00:00.123456789${nines}Z host app - - - msgnum:3"
injectmsg_literal "<34>1 2026-01-01T00:00:00.21800000Z host app - - - msgnum:4"
injectmsg_literal "<34>1 2026-01-01T00:00:00.123456789Z host app - - - msgnum:5"
injectmsg_literal "<34>1 2026-01-01T00:00:00.5Z host app - - - msgnum:6"
injectmsg_literal "<34>1 2026-01-01T00:00:00Z host app - - - msgnum:7"
injectmsg_literal "<34>2026 Jan  1 00:00:00.${zeros}218 host app: msgnum:8"
injectmsg_literal "<34>2026 Jan  1 00:00:00.5 host app: msgnum:9"
shutdown_when_empty
wait_shutdown

export EXPECTED='2026-01-01T00:00:00.000000Z 000000 2026-01-01T00:00:00.000000+00:00
2026-01-01T00:00:00.000000Z 000000 2026-01-01T00:00:00.000000+00:00
2026-01-01T00:00:00.123456Z 123456 2026-01-01T00:00:00.123456+00:00
2026-01-01T00:00:00.218000Z 218000 2026-01-01T00:00:00.218000+00:00
2026-01-01T00:00:00.123456Z 123456 2026-01-01T00:00:00.123456+00:00
2026-01-01T00:00:00.5Z 5 2026-01-01T00:00:00.500000+00:00
2026-01-01T00:00:00Z 0 2026-01-01T00:00:00.000000+00:00
2026-01-01T00:00:00.000000+00:00 000000 2026-01-01T00:00:00.000000+00:00
2026-01-01T00:00:00.5+00:00 5 2026-01-01T00:00:00.500000+00:00'
cmp_exact
exit_test
