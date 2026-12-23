#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Robson Pereira.
# Regression test for https://github.com/rsyslog/rsyslog/issues/8174
# A symlink glob input is followed by a plain file input that sits in
# the parent of the symlink directory, so the plain input's file edge
# becomes the first edge of that parent node. imfile used to attach the
# symlink target's directory watch to that first edge and crashed on
# the next rename in the target directory. Rotating the target must
# neither crash imfile nor lose the new file's line, and removing the
# symlink afterwards must leave the plain input working.
# The oracle is the exact set of lines in the output; the 60 s values
# are only upper bounds for waiting on output under a loaded CI host.
# This is part of the rsyslog testbench, released under ASL 2.0
. "${srcdir:=.}"/diag.sh init
. "$srcdir"/diag.sh check-inotify
export IMFILECHECKTIMEOUT="60"
mkdir "$RSYSLOG_DYNNAME.statefiles" "$RSYSLOG_DYNNAME.links" "$RSYSLOG_DYNNAME.targets"
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile"
       statefile.directory="'${RSYSLOG_DYNNAME}'.statefiles"
       mode="inotify")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.links/*.log" Tag="file:")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.sibling.log" Tag="file:")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfile" file="'${RSYSLOG_OUT_LOG}'" template="outfmt")
'
./inputfilegen -m 1 > "$RSYSLOG_DYNNAME.targets/app.log"
./inputfilegen -m 1 -i 1 > "$RSYSLOG_DYNNAME.sibling.log"
ln -s "$(pwd)/$RSYSLOG_DYNNAME.targets/app.log" "$RSYSLOG_DYNNAME.links/app.log"
startup
content_check_with_count "0000000" 2 $IMFILECHECKTIMEOUT

# rotate the symlink target the way logrotate (create mode) does
mv "$RSYSLOG_DYNNAME.targets/app.log" "$RSYSLOG_DYNNAME.targets/app.log.1"
./inputfilegen -m 1 -i 2 > "$RSYSLOG_DYNNAME.targets/app.log"
content_check_with_count "0000000" 3 $IMFILECHECKTIMEOUT

# removing the symlink rescans the edge that holds the target's
# directory watch; the plain input must keep working
rm "$RSYSLOG_DYNNAME.links/app.log"
./inputfilegen -m 1 -i 3 >> "$RSYSLOG_DYNNAME.sibling.log"
content_check_with_count "0000000" 4 $IMFILECHECKTIMEOUT

shutdown_when_empty
wait_shutdown
# the two inputs may deliver their first lines in either order
sort -o "$RSYSLOG_OUT_LOG" "$RSYSLOG_OUT_LOG"
export EXPECTED='00000000
00000001
00000002
00000003'
cmp_exact
exit_test
