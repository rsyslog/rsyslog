#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This is part of the rsyslog testbench, licensed under ASL 2.0
#
# Intent: imfile (default mode) passes a line to the rule engine without the
# syslog parser, so the message can contain NUL bytes. Template escaping
# (option.json, option.sql, option.stdsql) and the property options
# (uppercase, escape-cc, drop-cc, space-cc, secpath-replace, secpath-drop,
# compressspace, csv) must process the whole value by its byte length. Before
# the fix they stopped at the first NUL byte: the part after it was left
# unprocessed and the reported length no longer matched the buffer.
#
# Setup: one input file with two lines, each containing a NUL byte; one
# omfile action per option with its own output file.
# Oracle: after shutdown each output file must be byte-identical (cmp) to the
# expected result built with printf. There is no timing dependency beyond
# wait_file_lines on one of the outputs.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=2
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" tag="file:")

template(name="t_json" type="string" string="%msg%\n" option.json="on")
template(name="t_sql" type="string" string="%msg%\n" option.sql="on")
template(name="t_stdsql" type="string" string="%msg%\n" option.stdsql="on")
template(name="t_upper" type="string" string="%msg:::uppercase%\n")
template(name="t_esccc" type="string" string="%msg:::escape-cc%\n")
template(name="t_dropcc" type="string" string="%msg:::drop-cc%\n")
template(name="t_spacecc" type="string" string="%msg:::space-cc%\n")
template(name="t_secrep" type="string" string="%msg:::secpath-replace%\n")
template(name="t_secdrop" type="string" string="%msg:::secpath-drop%\n")
template(name="t_compress" type="string" string="%msg:::compressspace%\n")
template(name="t_csv" type="string" string="%msg:::csv%\n")

if $syslogtag == "file:" then {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="t_json")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.sql" template="t_sql")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.stdsql" template="t_stdsql")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.upper" template="t_upper")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.esccc" template="t_esccc")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.dropcc" template="t_dropcc")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.spacecc" template="t_spacecc")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.secrep" template="t_secrep")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.secdrop" template="t_secdrop")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.compress" template="t_compress")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.csv" template="t_csv")
}
'
# line 1: quote, apostrophe, slash and a double space around a NUL byte
# line 2: ".." followed by a NUL byte (path special case)
printf 'A"b'"'"'c\000d"e'"'"'f/g  h\n..\000x\n' > $RSYSLOG_DYNNAME.input
startup
shutdown_when_empty
wait_shutdown

check_bytes() { # $1 = file suffix, $2 = printf format of the expected content
	printf "$2" > $RSYSLOG_DYNNAME.expected
	if ! cmp -s "$RSYSLOG_DYNNAME.$1" $RSYSLOG_DYNNAME.expected; then
		echo "FAIL: output for $1 differs from expectation; expected / actual:"
		od -c $RSYSLOG_DYNNAME.expected
		od -c "$RSYSLOG_DYNNAME.$1"
		error_exit 1
	fi
}

Q="'"
check_bytes out.log  'A\\"b'$Q'c\\u0000d\\"e'$Q'f/g  h\n..\\u0000x\n'
check_bytes sql      'A"b\\'$Q'c\\0d"e\\'$Q'f/g  h\n..\\0x\n'
check_bytes stdsql   'A"b'$Q$Q'c\000d"e'$Q$Q'f/g  h\n..\000x\n'
check_bytes upper    'A"B'$Q'C\000D"E'$Q'F/G  H\n..\000X\n'
check_bytes esccc    'A"b'$Q'c#000d"e'$Q'f/g  h\n..#000x\n'
check_bytes dropcc   'A"b'$Q'cd"e'$Q'f/g  h\n..x\n'
check_bytes spacecc  'A"b'$Q'c d"e'$Q'f/g  h\n.. x\n'
check_bytes secrep   'A"b'$Q'c_d"e'$Q'f_g  h\n.._x\n'
check_bytes secdrop  'A"b'$Q'cd"e'$Q'fg  h\n..x\n'
check_bytes compress 'A"b'$Q'c\000d"e'$Q'f/g h\n..\000x\n'
check_bytes csv      '"A""b'$Q'c\000d""e'$Q'f/g  h"\n"..\000x"\n'
exit_test
