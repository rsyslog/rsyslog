#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that files and symlinks which reappear while the deleted ones still
# wait for FILE_DELETE_DELAY are picked up. When many files are removed at
# once, imfile checks the waiting ones at most once per second in the scans
# caused by the removals. This must not hide a new file of the same name.
# All watched files and links are removed and half of them are created again
# at once, the links with a new target. The deleted files are still open in
# imfile, so a new file always has another inode.
# The test passes if the line of each new file shows up within REAPPEAR_WAIT
# seconds and every line exactly once. The limit is far above the delete
# delay (5 seconds) to allow for slow machines.
# This is part of the rsyslog testbench, licensed under ASL 2.0
. "${srcdir:=.}"/diag.sh init
. "$srcdir"/diag.sh check-inotify-only

export NUM=40 # files and also links; the even ones reappear
export REAPPEAR_WAIT=30
INPUT_DIR="$RSYSLOG_DYNNAME.input.dir"
TARGET_DIR="$RSYSLOG_DYNNAME.target.dir"

generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/imfile/.libs/imfile" mode="inotify")
input(type="imfile" tag="file:" file="./'$INPUT_DIR'/*.log")

template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "-line-" then
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
'

mkdir "$INPUT_DIR" "$TARGET_DIR"
for i in $(seq 1 $NUM); do
	echo "file-line-old-$i-" > "$INPUT_DIR/f$i.log"
	echo "link-line-old-$i-" > "$TARGET_DIR/old$i"
	ln -s "$PWD/$TARGET_DIR/old$i" "$INPUT_DIR/l$i.log"
done
startup
wait_file_lines "$RSYSLOG_OUT_LOG" $(( 2 * NUM ))

for i in $(seq 2 2 $NUM); do
	echo "link-line-new-$i-" > "$TARGET_DIR/new$i"
done
rm "$INPUT_DIR"/*.log
for i in $(seq 2 2 $NUM); do
	echo "file-line-new-$i-" > "$INPUT_DIR/f$i.log"
	ln -s "$PWD/$TARGET_DIR/new$i" "$INPUT_DIR/l$i.log"
done
wait_file_lines "$RSYSLOG_OUT_LOG" $(( 3 * NUM )) $REAPPEAR_WAIT

# data appended later must arrive as well
echo "file-line-late-" >> "$INPUT_DIR/f2.log"
echo "link-line-late-" >> "$TARGET_DIR/new2"
wait_file_lines "$RSYSLOG_OUT_LOG" $(( 3 * NUM + 2 )) $REAPPEAR_WAIT

shutdown_when_empty
wait_shutdown
for i in $(seq 1 $NUM); do
	content_count_check "file-line-old-$i-" 1
	content_count_check "link-line-old-$i-" 1
done
for i in $(seq 2 2 $NUM); do
	content_count_check "file-line-new-$i-" 1
	content_count_check "link-line-new-$i-" 1
done
content_count_check "file-line-late-" 1
content_count_check "link-line-late-" 1
exit_test
