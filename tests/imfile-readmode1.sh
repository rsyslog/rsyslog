#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# imfile readMode="1" (paragraph mode): a record ends at an empty line.
# The same static file is read by four inputs that differ only in how a LF
# inside a record is represented:
#   esc   - escapeLF on, default replacement "#012"
#   noesc - escapeLF off, the LF is kept
#   empty - escapeLF on, escapeLF.replacement="" (lines are joined)
#   emptynoesc - escapeLF off with replacement "" (LF kept)
# The last two are a regression check: up to 2026-11 an empty replacement
# kept the record from ever ending, so nothing at all was emitted.
# A second empty line in a row must not create an empty message, and the
# final paragraph has no closing empty line, so it must not be emitted.
# Oracle: each output file is compared exactly after it has the expected
# number of lines (wait_file_lines), so no timing assumption is involved.
. ${srcdir:=.}/diag.sh init
require_plugin imfile
generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/imfile/.libs/imfile")
template(name="outfmt" type="string" string="%rawmsg%\n")
'
for v in esc noesc empty emptynoesc; do
	case $v in
	esc)        p='escapeLF="on"';;
	noesc)      p='escapeLF="off"';;
	empty)      p='escapeLF="on" escapeLF.replacement=""';;
	emptynoesc) p='escapeLF="off" escapeLF.replacement=""';;
	esac
	add_conf '
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input.'$v'" Tag="file:" readMode="1" '"$p"' ruleset="'$v'")
ruleset(name="'$v'") { action(type="omfile" file="'$RSYSLOG_DYNNAME'.out.'$v'" template="outfmt") }
'
	printf 'first a\nfirst b\n\nsecond a\n  second b\nsecond c\n\n\nthird a\n' > $RSYSLOG_DYNNAME.input.$v
done
startup
wait_file_lines $RSYSLOG_DYNNAME.out.esc 2
wait_file_lines $RSYSLOG_DYNNAME.out.empty 2
wait_file_lines $RSYSLOG_DYNNAME.out.noesc 5
wait_file_lines $RSYSLOG_DYNNAME.out.emptynoesc 5
shutdown_when_empty
wait_shutdown

export EXPECTED='first a#012first b
second a#012  second b#012second c'
cmp_exact $RSYSLOG_DYNNAME.out.esc
export EXPECTED='first afirst b
second a  second bsecond c'
cmp_exact $RSYSLOG_DYNNAME.out.empty
export EXPECTED='first a
first b
second a
  second b
second c'
cmp_exact $RSYSLOG_DYNNAME.out.noesc
cmp_exact $RSYSLOG_DYNNAME.out.emptynoesc
exit_test
