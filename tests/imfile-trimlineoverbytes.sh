#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# imfile trimLineOverBytes cuts records longer than the limit, in readMode
# 0 and 2 (readMode 2 joins the indented continuation line first). Short
# records are not touched.
# Oracle: the cut prefix is present and the text after the cut is absent.
# The exact end of a cut record is deliberately not checked here: the
# stream layer historically appends a LF after the cut.
# Waiting for the short record "last" (readMode 2 emits it once it sees the
# following line "end") ensures all records were processed before the checks.
. ${srcdir:=.}/diag.sh init
require_plugin imfile
generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/imfile/.libs/imfile")
template(name="outfmt" type="string" string="<%rawmsg%>\n")
'
for m in 0 2; do
	add_conf '
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input.'$m'" Tag="file:" readMode="'$m'" trimLineOverBytes="12" ruleset="m'$m'")
ruleset(name="m'$m'") { action(type="omfile" file="'$RSYSLOG_DYNNAME'.out.'$m'" template="outfmt") }
'
	printf 'short\n0123456789ABcut-away\nlong one\n cont-cut\nlast\nend\n' > $RSYSLOG_DYNNAME.input.$m
done
startup
wait_content "<last" $RSYSLOG_DYNNAME.out.0
wait_content "<last" $RSYSLOG_DYNNAME.out.2
shutdown_when_empty
wait_shutdown
for m in 0 2; do
	content_check "<short>" $RSYSLOG_DYNNAME.out.$m
	content_check "<0123456789AB" $RSYSLOG_DYNNAME.out.$m
	check_not_present "cut-away" $RSYSLOG_DYNNAME.out.$m
done
# readMode 0: each line on its own, "long one" is short enough
content_check "<long one>" $RSYSLOG_DYNNAME.out.0
content_check "< cont-cut>" $RSYSLOG_DYNNAME.out.0
# readMode 2: "long one" + LF + " cont-cut" is joined, then cut at 12 bytes
content_check "<long one#012" $RSYSLOG_DYNNAME.out.2
check_not_present "cont-cut" $RSYSLOG_DYNNAME.out.2
exit_test
