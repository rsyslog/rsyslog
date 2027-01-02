#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check how omfile, when rsyslogd runs as root, treats symbolic links in the
# output path that do not belong to root. An account that may write to a log
# directory (for example through dirOwner) can use them to direct root's log
# output, new files and new directories to any place.
# Each message selects one path. The links "foreign*" belong to another user
# id, the links "own*" to root.
# - strict: no file behind "foreign*" is changed, and no file or directory is
#   created there. Links of root are followed in the directory part (this also
#   covers a relative link with ".." and a chain of links), but not as the output
#   file itself. The error names the action, the path, the link, its owner, the
#   reason and the solutions, and comes once per action although the path is
#   used several times. No other error is logged for the refused messages, also
#   if the file name is static and the file does not exist yet.
# - followSymlinks="off" has the same effect, and the error names it as reason.
# - default: all links are followed as in older versions. There is exactly one
#   warning per link of another user with the same information, and none for
#   links of root. With dynaFileCacheSize="1" the files are opened again for
#   each message, which must not repeat the warning.
# - followSymlinks="on" and backward-compatible defaults: no message at all.
# Needs root, because only root can give links to another user.
. ${srcdir:=.}/diag.sh init
if [ "$(id -u)" != "0" ]; then
	echo "test requires root"
	skip_test
fi

# messages show the resolved directory of a link
B="$(pwd -P)/$RSYSLOG_DYNNAME.dirs"
T="$(pwd -P)/$RSYSLOG_DYNNAME.targets"
MSGS="$RSYSLOG_DYNNAME.messages"
prepare() {
	rm -rf "$B" "$T" "$MSGS"
	mkdir -p "$B/foreignfile" "$B/ownfile" "$B/ownnew" "$T/d1" "$T/d2/sub" "$T/d3" "$T/d4"
	: > "$T/f1"
	: > "$T/f2"
	ln -s "$T/f1" "$B/foreignfile/out.log"
	ln -s "$T/d1" "$B/foreigndir"
	ln -s "$T/f2" "$B/ownfile/out.log"
	ln -s "$T/new" "$B/ownnew/out.log"
	ln -s "../$RSYSLOG_DYNNAME.targets/d2/sub/../chain" "$B/owndir"
	ln -s "$T/d3" "$T/d2/chain"
	chown_link 65534 "$B/foreignfile/out.log" "$B/foreigndir" || skip_test
	chown 65534 "$B"
}
writecfg() {
	generate_conf
	add_conf '
'"$1"'
template(name="dynfile" type="string" string="'$B'/%programname%/out.log")
template(name="deep" type="string" string="'$B'/%programname%/made/out.log")
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "deep-test" then
	action(type="omfile" dynaFile="deep" template="outfmt" createDirs="on")
else if $msg contains "on-test" then
	action(type="omfile" dynaFile="dynfile" template="outfmt" followSymlinks="on")
else if $msg contains "static-test" then
	action(type="omfile" file="'$B'/foreigndir/static/out.log" template="outfmt")
else if $msg contains "off-test" then
	action(type="omfile" dynaFile="dynfile" template="outfmt" followSymlinks="off")
else if $msg contains "link-test" then
	action(type="omfile" dynaFile="dynfile" template="outfmt" dynaFileCacheSize="1")
else
	action(type="omfile" file="'$MSGS'" template="outfmt")
'
}
expect_empty() {
	if { [ -f "$1" ] && [ -s "$1" ]; } || { [ -d "$1" ] && [ -n "$(ls -A "$1")" ]; }; then
		echo "FAIL: $1 was reached through a link of another user"
		ls -lnR "$1"
		error_exit 1
	fi
}

# send <test name> <name of the path>...
send() {
	local text="$1"
	shift
	for name in "$@"; do
		injectmsg_literal "<167>Mar  1 01:00:00 host $name: $text"
	done
}
strict='global(compatibility.defaults.secure="strict")'

prepare
writecfg "$strict"
startup
send link-test foreignfile foreigndir ownfile ownnew owndir foreignfile foreigndir
send deep-test foreigndir
for name in static static static static static static static static; do
	send static-test $name
done
shutdown_when_empty
wait_shutdown
expect_empty "$T/f1"
expect_empty "$T/d1"
expect_empty "$T/f2"
[ ! -e "$T/new" ] || error_exit 1 "$T/new was created through a link"
content_check "link-test" "$T/d3/out.log"
content_count_check "cannot write to '$B/foreigndir/out.log' (action(type=\"omfile\" dynaFile=\"dynfile\"))" 1 "$MSGS"
content_count_check "cannot write to '$B/foreigndir/made/out.log' (action(type=\"omfile\" dynaFile=\"deep\"))" 1 "$MSGS"
content_count_check "cannot write to '$B/foreigndir/static/out.log' (action(type=\"omfile\" file=" 1 "$MSGS"
check_not_present "Could not open dynamic file" "$MSGS"
check_not_present "creating parent" "$MSGS"
check_not_present "message lost" "$MSGS"
content_count_check "symbolic link '$B/foreigndir' in this path belongs to user id 65534, not to root" 3 "$MSGS"
content_count_check "the output file is a symbolic link (owner: user id 65534)" 1 "$MSGS"
content_count_check "the output file is a symbolic link (owner: user id 0)" 2 "$MSGS"
content_count_check "refused because of $strict. To solve this, do one of the following: (1) configure the" 6 "$MSGS"
content_count_check "(chown -h root)" 3 "$MSGS"
content_count_check 'set followSymlinks="on" in this action' 6 "$MSGS"

prepare
writecfg ''
startup
send link-test foreignfile foreigndir ownfile ownnew owndir foreignfile foreigndir
send off-test foreigndir owndir
shutdown_when_empty
wait_shutdown
for target in f1 d1/out.log f2 new d3/out.log; do
	content_check "link-test" "$T/$target"
done
content_check "off-test" "$T/d3/out.log"
check_not_present "off-test" "$T/d1/out.log"
content_count_check 'refused because of followSymlinks="off". To solve this' 1 "$MSGS"
content_count_check "via symbolic link '" 2 "$MSGS"
content_count_check "via symbolic link '$B/foreignfile/out.log', which belongs to user id 65534, not to root" 1 "$MSGS"
content_count_check "via symbolic link '$B/foreigndir', which belongs to user id 65534, not to root" 1 "$MSGS"
content_count_check "but $strict refuses it. To solve this, do one of the following" 2 "$MSGS"

prepare
writecfg ''
startup
send on-test foreigndir
shutdown_when_empty
wait_shutdown
content_check "on-test" "$T/d1/out.log"
check_not_present "symbolic link '" "$MSGS"

prepare
writecfg 'global(compatibility.defaults.secure="backward-compatible")'
startup
send link-test foreignfile
shutdown_when_empty
wait_shutdown
content_check "link-test" "$T/f1"
check_not_present "symbolic link '" "$MSGS"

rm -rf "$B" "$T"
exit_test
