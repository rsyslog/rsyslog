#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Both regex and indentation-based framing should remove a line break
# for an empty replacement. Exact comparison checks the original spaces
# and the next record. A final line delimits the next record.
# Written in 2019 by Rainer Gerhards
# This is part of the rsyslog testbench, licensed under ASL 2.0
# TEST_IMFILE_INDENT=1 selects readMode="2" (imfile-readmode2-empty-replacement.sh),
# TEST_IMFILE_YAML=1 sets up that input through the YAML frontend
# (yaml-imfile-readmode2-empty-replacement.sh).
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
. ${srcdir:=.}/diag.sh init
framing='startmsg.regex="^msg"'
if [ "$TEST_IMFILE_INDENT" = 1 ]; then framing='readMode="2"'; fi
generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/imfile/.libs/imfile")

template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="output") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
if [ "$TEST_IMFILE_YAML" = 1 ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
inputs:
  - type: imfile
    ruleset: output
    escapeLF.replacement: ""
    file: "./$RSYSLOG_DYNNAME.input"
    tag: "file:"
    readMode: "2"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
input(type="imfile" ruleset="output" escapelf.replacement=""
	File="./'$RSYSLOG_DYNNAME'.input" tag="file:" '"$framing"')
'
fi
# make sure file exists when rsyslog starts up
echo 'msg 1 part 1
 msg 1 part 2
msg 2
msg INVISIBLE by design' > $RSYSLOG_DYNNAME.input
startup
export NUMMESSAGES=2
shutdown_when_empty
wait_shutdown
export EXPECTED='msg 1 part 1 msg 1 part 2
msg 2'
cmp_exact
exit_test
