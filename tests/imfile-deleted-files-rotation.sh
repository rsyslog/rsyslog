#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that files which were deleted and still wait for FILE_DELETE_DELAY
# do not keep imfile from detecting the rotation of another file of the same
# wildcard input. The deleted files are newer than the rotated one and thus
# in front of it in imfile's list of active files. The log file is rotated
# twice by rename, with one line written after each rotation.
# The test passes if each line shows up in the output within ROTATION_WAIT
# seconds and exactly once. Without the fix, the first rotation is noticed
# only after the deleted files have expired one after the other (about
# 6 seconds per file), so the wait times out.
# This is part of the rsyslog testbench, licensed under ASL 2.0
. "${srcdir:=.}"/diag.sh init
. "$srcdir"/diag.sh check-inotify-only

export DELETED_FILES=8
export ROTATION_WAIT=20
INPUT_DIR="$RSYSLOG_DYNNAME.input.dir"

generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/imfile/.libs/imfile" mode="inotify")
input(type="imfile" tag="file:" file="./'$INPUT_DIR'/*.log")

template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "-line-" then
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
'

mkdir "$INPUT_DIR"
echo "app-line-1" > "$INPUT_DIR/app.log"
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 1

# files that show up later are put in front of app.log
for i in $(seq 1 $DELETED_FILES); do
	echo "other-line-$i" > "$INPUT_DIR/other$i.log"
done
wait_file_lines "$RSYSLOG_OUT_LOG" $(( DELETED_FILES + 1 ))
for i in $(seq 1 $DELETED_FILES); do
	rm "$INPUT_DIR/other$i.log"
done

# the rotated names do not match the wildcard
mv "$INPUT_DIR/app.log" "$INPUT_DIR/app.log.1"
echo "app-line-2" > "$INPUT_DIR/app.log"
wait_file_lines "$RSYSLOG_OUT_LOG" $(( DELETED_FILES + 2 )) $ROTATION_WAIT

mv "$INPUT_DIR/app.log" "$INPUT_DIR/app.log.2"
echo "app-line-3" > "$INPUT_DIR/app.log"
wait_file_lines "$RSYSLOG_OUT_LOG" $(( DELETED_FILES + 3 )) $ROTATION_WAIT

shutdown_when_empty
wait_shutdown
content_count_check "app-line-1" 1
content_count_check "app-line-2" 1
content_count_check "app-line-3" 1
content_count_check "other-line-" $DELETED_FILES
exit_test
