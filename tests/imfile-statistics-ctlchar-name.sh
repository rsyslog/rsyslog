#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This is part of the rsyslog testbench, licensed under ASL 2.0
#
# Check that control characters in a statistics object name cannot split a
# legacy-format impstats line into several records. imfile names its per-file
# statistics object after the watched file, so the stimulus is an empty file
# whose name contains "<LF>FORGED-RECORD<LF>" in a wildcard-watched directory.
# The oracle is the statistics output, both as submitted to a ruleset and as
# written to log.file: the test waits for the imfile counters of that file,
# then passes if they are on ONE line together with the complete file name
# (line feeds replaced by spaces) and fails if any line starts with the text
# from the file name.
. ${srcdir:=.}/diag.sh init
require_plugin impstats

generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")

template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="stats") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}

module(load="../plugins/imfile/.libs/imfile")
module(load="../plugins/impstats/.libs/impstats"
	log.file="./'$RSYSLOG_DYNNAME'.stats.log"
	ruleset="stats"
	interval="1")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input.d/*.log" Tag="file:")
'

mkdir "$RSYSLOG_DYNNAME.input.d"
: > "$RSYSLOG_DYNNAME.input.d/x"$'\n'"FORGED-RECORD"$'\n'".log"
startup
# The tail of the file name is followed by the counters with and without the
# fix, so these waits do not depend on the outcome.
wait_content '\.log: origin=imfile' "$RSYSLOG_OUT_LOG"
wait_content '\.log: origin=imfile' "$RSYSLOG_DYNNAME.stats.log"
shutdown_when_empty
wait_shutdown

for f in "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.stats.log"; do
	content_check "$RSYSLOG_DYNNAME.input.d/x FORGED-RECORD .log: origin=imfile" "$f"
	check_not_present '^FORGED-RECORD' "$f"
done

exit_test
