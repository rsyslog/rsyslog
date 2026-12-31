#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check dirGroup for new directories that rsyslogd may not read, because a
# umask removed the owner's read permission. An unprivileged rsyslogd checks
# such a directory in a separate way, and that must still refuse a directory
# that was moved under the name of the one it has just created.
# The preload helper of omfile-dirgroup-swap.sh is used:
# - "swapdir" is replaced by an existing directory of the same user that holds
#   a file and has mode 0300, so it cannot be read either. Its group and mode
#   must stay unchanged.
# - "kept" loses the owner's read permission right after it was created, as a
#   umask would do. It must get the configured group, keep mode 0355
#   (dirCreateMode 0755 without that bit) and receive the file.
# A umask cannot be used directly: it would also hide the testbench's own
# files, such as the pid file. As root, any directory can be read, so the
# separate path is not used and the test is skipped.
. ${srcdir:=.}/diag.sh init
platform="$(uname)"
if [ "$platform" != "Linux" ]; then
	echo "platform is \"$platform\" - test requires LD_PRELOAD support"
	skip_test
fi
if [ "$(id -u)" = "0" ]; then
	echo "test needs an unprivileged user, root may read any directory"
	skip_test
fi
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"

export SWAP_BASE="$RSYSLOG_DYNNAME.dirs"
export SWAP_OTHER="$PWD/$RSYSLOG_DYNNAME.other"
rm -rf "$SWAP_BASE" "$SWAP_OTHER"
mkdir "$SWAP_OTHER"
: > "$SWAP_OTHER/existing-file"
chmod 0300 "$SWAP_OTHER"
old_gid="$(stat -c "%g" "$SWAP_OTHER")"

new_gid=""
mkdir "$SWAP_BASE"
for gid in $(id -G); do
	if [ "$gid" != "$old_gid" ] && chgrp "$gid" "$SWAP_BASE" 2>/dev/null; then
		new_gid="$gid"
		break
	fi
done
rmdir "$SWAP_BASE"
if [ -z "$new_gid" ]; then
	echo "test requires a second group that directories can be changed to"
	chmod 0700 "$SWAP_OTHER"
	rm -rf "$SWAP_OTHER"
	skip_test
fi

generate_conf
add_conf '
template(name="dynfile" type="string" string="'$SWAP_BASE'/%programname%/out.log")
template(name="outfmt" type="string" string="%msg%\n")

if $msg contains "dirgroup-test" then
	action(type="omfile" dynaFile="dynfile" template="outfmt"
	       dirCreateMode="0755" dirGroupNum="'$new_gid'")
'

export RSYSLOG_PRELOAD=.libs/liboverride_mkdir_swap.so
export RSYSLOG_TEST_MKDIR_MOVE_NAME="swapdir"
export RSYSLOG_TEST_MKDIR_MOVE_SOURCE="$SWAP_OTHER"
export RSYSLOG_TEST_MKDIR_NOREAD_NAME="kept"
startup
injectmsg_literal '<167>Mar  1 01:00:00 host swapdir: dirgroup-test'
injectmsg_literal '<167>Mar  1 01:00:00 host kept: dirgroup-test'
shutdown_when_empty
wait_shutdown

actual="$(stat -c "%a %g" "$SWAP_BASE/swapdir")"
if [ "$actual" != "300 $old_gid" ]; then
	echo "FAIL: directory moved in: mode and group $actual, expected 300 $old_gid"
	error_exit 1
fi
chmod 0700 "$SWAP_BASE/swapdir"
if [ ! -f "$SWAP_BASE/swapdir/existing-file" ]; then
	echo "FAIL: preload helper did not replace the new directory"
	ls -lnR "$SWAP_BASE"
	error_exit 1
fi
actual="$(stat -c "%a %g" "$SWAP_BASE/kept")"
if [ "$actual" != "355 $new_gid" ]; then
	echo "FAIL: new directory: mode and group $actual, expected 355 $new_gid"
	error_exit 1
fi
chmod 0755 "$SWAP_BASE/kept"
content_check "dirgroup-test" "$SWAP_BASE/kept/out.log"

rm -rf "$SWAP_BASE" "$SWAP_OTHER"
exit_test
