#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: format_time() and parse_json() must stay inside their input when
# the format or the JSON text comes from a variable.
#  - format_time() with an unknown format returned uninitialized stack
#    bytes; with a number as format it used the number as a string object.
#  - parse_json() after an unterminated comment checked for trailing
#    garbage one byte behind the input.
# The values come from local variables so the config optimizer cannot fold
# them into constants.
# Oracle: the exact output below. Under ASan the old code aborts rsyslogd
# (heap-buffer-overflow, or a crash on the format number), so no output
# line is written; without ASan the old outputs differ (stray bytes,
# empty format_time results).
# There is no YAML companion: the translation to YAML does not keep the escaped
# dollar sign in strings. Scripts are the same for both formats.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="string"
	 string="%$.tunk%|%$.tnum%|%$.pj%\n")
if $msg contains "msgnum" then {
	set $.fmt = "date-unix";
	set $.fmtnum = 5;
	set $.json = "{\"a\":1}//x";
	set $.tunk = format_time(1507165811, $.fmt);
	set $.tnum = format_time(1507165811, $.fmtnum);
	set $.pj = parse_json($.json, "\$!parsed");
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
export EXPECTED='1507165811|1507165811|0'
cmp_exact
exit_test
