#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check that omfile applies dirGroup to the directory it has created and not
# to whatever the directory's name refers to afterwards. Whoever may write to
# the parent can put something else under the name before the owner is set. A
# preload helper does this deterministically, right after rsyslogd has created
# the directory: "swaplink" is replaced by a symbolic link to a victim
# directory, and "swapdir" by another existing directory. The test fails if
# the group of the victim or of the other directory changed. It also fails if
# the helper did not replace the directories, or if a directory that was left
# alone did not receive the configured group.
# The directory "noread" is created with mode 0300. An unprivileged rsyslogd
# cannot open such a directory for reading, but must still set the group, keep
# exactly that mode and write the file. (As root this part always passes.)
. ${srcdir:=.}/diag.sh init
platform="$(uname)"
if [ "$platform" != "Linux" ]; then
	echo "platform is \"$platform\" - test requires LD_PRELOAD support"
	skip_test
fi
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"

export SWAP_BASE="$RSYSLOG_DYNNAME.dirs"
export SWAP_VICTIM="$PWD/$RSYSLOG_DYNNAME.victim"
export SWAP_OTHER="$PWD/$RSYSLOG_DYNNAME.other"
rm -rf "$SWAP_BASE" "$SWAP_VICTIM" "$SWAP_OTHER"
mkdir "$SWAP_VICTIM" "$SWAP_OTHER"
: > "$SWAP_OTHER/existing-file"
old_gid="$(stat -c "%g" "$SWAP_VICTIM")"

# We need a group the daemon may hand directories to: one of our own groups,
# or any other one if we are root.
candidates="$(id -G)"
if [ "$(id -u)" = "0" ]; then
	candidates="$candidates $((old_gid + 1))"
fi
new_gid=""
mkdir "$SWAP_BASE"
for gid in $candidates; do
	if [ "$gid" != "$old_gid" ] && chgrp "$gid" "$SWAP_BASE" 2>/dev/null; then
		new_gid="$gid"
		break
	fi
done
rmdir "$SWAP_BASE"
if [ -z "$new_gid" ]; then
	echo "test requires a second group that directories can be changed to"
	rm -rf "$SWAP_VICTIM" "$SWAP_OTHER"
	skip_test
fi

generate_conf
add_conf '
template(name="dynfile" type="string" string="'$SWAP_BASE'/%programname%/out.log")
template(name="outfmt" type="string" string="%msg%\n")

if $msg contains "dirgroup-test" then
	action(type="omfile" dynaFile="dynfile" template="outfmt"
	       dirCreateMode="0755" dirGroupNum="'$new_gid'")
if $msg contains "noread-test" then
	action(type="omfile" dynaFile="dynfile" template="outfmt"
	       dirCreateMode="0300" dirGroupNum="'$new_gid'")
'

export RSYSLOG_PRELOAD=.libs/liboverride_mkdir_swap.so
export RSYSLOG_TEST_MKDIR_LINK_NAME="swaplink"
export RSYSLOG_TEST_MKDIR_LINK_TARGET="$SWAP_VICTIM"
export RSYSLOG_TEST_MKDIR_MOVE_NAME="swapdir"
export RSYSLOG_TEST_MKDIR_MOVE_SOURCE="$SWAP_OTHER"
startup
injectmsg_literal '<167>Mar  1 01:00:00 host swaplink: dirgroup-test'
injectmsg_literal '<167>Mar  1 01:00:00 host swapdir: dirgroup-test'
injectmsg_literal '<167>Mar  1 01:00:00 host kept: dirgroup-test'
injectmsg_literal '<167>Mar  1 01:00:00 host noread: noread-test'
shutdown_when_empty
wait_shutdown

if [ ! -L "$SWAP_BASE/swaplink" ] || [ ! -f "$SWAP_BASE/swapdir/existing-file" ]; then
	echo "FAIL: preload helper did not replace the new directories"
	ls -lnR "$SWAP_BASE"
	error_exit 1
fi
actual_gid="$(stat -c "%g" "$SWAP_VICTIM")"
if [ "$actual_gid" != "$old_gid" ]; then
	echo "FAIL: dirGroup was applied to the link target: group $actual_gid, expected $old_gid"
	error_exit 1
fi
actual_gid="$(stat -c "%g" "$SWAP_BASE/swapdir")"
if [ "$actual_gid" != "$old_gid" ]; then
	echo "FAIL: dirGroup was applied to a directory moved in: group $actual_gid, expected $old_gid"
	error_exit 1
fi
actual_gid="$(stat -c "%g" "$SWAP_BASE/kept")"
if [ "$actual_gid" != "$new_gid" ]; then
	echo "FAIL: dirGroup was not applied to a new directory: group $actual_gid, expected $new_gid"
	error_exit 1
fi
content_check "dirgroup-test" "$SWAP_BASE/kept/out.log"
actual="$(stat -c "%a %g" "$SWAP_BASE/noread")"
if [ "$actual" != "300 $new_gid" ]; then
	echo "FAIL: directory with mode 0300: mode and group $actual, expected 300 $new_gid"
	error_exit 1
fi
content_check "noread-test" "$SWAP_BASE/noread/out.log"

chmod 0700 "$SWAP_BASE/noread" # so that an unprivileged user can remove it

rm -rf "$SWAP_BASE" "$SWAP_VICTIM" "$SWAP_OTHER"
exit_test
