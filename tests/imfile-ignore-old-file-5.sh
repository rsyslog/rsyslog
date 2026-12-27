#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# In polling mode ignore a file older than seven days until an append
# refreshes its mtime. A second fresh control file, published only after
# delivery of the first, requires a new wildcard scan. This lets the first
# walk visit the old input in either order before we require no output.
# After the append, require every original and new ID exactly once.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
global(workDirectory="'"$RSYSLOG_DYNNAME"'.spool")
module(load="../plugins/imfile/.libs/imfile"
       mode="polling"
       pollingInterval="1")
input(type="imfile"
      File="./'"$RSYSLOG_DYNNAME"'.input"
      ignoreolderthan="604800"
      Tag="file:"
      ruleset="ruleset")
input(type="imfile"
      File="./'"$RSYSLOG_DYNNAME"'.control.*"
      ignoreolderthan="604800"
      Tag="control:"
      ruleset="control")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="ruleset") {
	action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
}
ruleset(name="control") {
	action(type="omfile" file="'"$RSYSLOG2_OUT_LOG"'" template="outfmt")
}
'

./inputfilegen -m 1000 > "$RSYSLOG_DYNNAME.input" || error_exit 1
touch -m -t 201806010000.00 "$RSYSLOG_DYNNAME.input" || error_exit 1
./inputfilegen -m 1 -i 2000 > "$RSYSLOG_DYNNAME.control.1" || error_exit 1
./inputfilegen -m 1 -i 2001 > "$RSYSLOG_DYNNAME.pending" || error_exit 1

startup
wait_content '^00002000$' "$RSYSLOG2_OUT_LOG"
mv "$RSYSLOG_DYNNAME.pending" "$RSYSLOG_DYNNAME.control.2" || error_exit 1
wait_content '^00002001$' "$RSYSLOG2_OUT_LOG"
wait_queueempty
check_file_not_exists "$RSYSLOG_OUT_LOG"

./inputfilegen -m 1000 -i 1000 >> "$RSYSLOG_DYNNAME.input" || error_exit 1
wait_seq_check 0 1999
shutdown_when_empty
wait_shutdown
seq_check 0 1999
seq_check2 2000 2001
exit_test
