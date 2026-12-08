#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# imklog must handle empty lines and lines shorter than a kernel prefix
# without reading past their end. An empty line directly followed by a
# timestamped line used to make the timestamp strip read the next line
# and compute a wrapped memmove() length (crash). A "<" that ends a
# completely filled receive buffer used to be read past the heap buffer
# (visible with ASan; maxMessageSize above the 128 KiB stack buffer).
# Oracle: rsyslogd survives and every line yields the expected message.
# The input file is exactly maxMessageSize bytes, so the first read()
# from the LogPath file fills the buffer completely.
. ${srcdir:=.}/diag.sh init
MAXSIZE=200000
printf '\n<6>[    1.000000] msgnum:1\n<\n<6\n<6>\n<6>[\n<6>[1.\n<6>[1.0\n<6>msgnum:2 ' \
	> "$RSYSLOG_DYNNAME.kmsg"
# fill up so that the file ends with "<\n" at exactly MAXSIZE bytes
fill=$((MAXSIZE - $(wc -c < "$RSYSLOG_DYNNAME.kmsg") - 3))
{
	head -c $fill /dev/zero | tr '\0' 'x'
	printf '\n<\n'
} >> "$RSYSLOG_DYNNAME.kmsg"
if [ "$(wc -c < "$RSYSLOG_DYNNAME.kmsg")" -ne $MAXSIZE ]; then
	echo "test setup error: input file size is not $MAXSIZE"
	error_exit 100
fi
generate_conf
add_conf '
global(maxMessageSize="'$MAXSIZE'")
module(load="../plugins/imklog/.libs/imklog" logpath="'$RSYSLOG_DYNNAME'.kmsg")

template(name="outfmt" type="string"
	 string="%syslogfacility-text%.%syslogseverity-text% [%msg:1:12%]\n")
if $syslogtag == "kernel:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 10
shutdown_when_empty
wait_shutdown
export EXPECTED='kern.info []
kern.info [ msgnum:1]
kern.info [<]
kern.info [<6]
kern.info []
kern.info [[]
kern.info [[1.]
kern.info [[1.0]
kern.info [msgnum:2 xxx]
kern.info [<]'
cmp_exact
exit_test
