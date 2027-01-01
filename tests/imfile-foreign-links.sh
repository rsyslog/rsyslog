#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check that imfile, with followForeignSymlinks="off" or with strict secure
# defaults, follows a symbolic link only if it belongs to root, to the
# user rsyslogd runs as, or to the owner of its target. Otherwise an account
# that may write to a monitored directory could have rsyslogd log files which
# this account cannot read itself.
# The user ids A and B stand for two such accounts; rsyslogd runs as root, and
# files with "secret" in their text belong to root and are reachable only
# through links that must be refused: directly, through a directory, through a
# chain with a link of root, through the link of a third account, through /proc,
# through "..", which follows a link of A to A's own directory in File (also via a link of root in there), and
# through a second name (hard link) of a link of root or of the owner of the
# target. Each allowed kind of link leads to a file with "allowed" in its text.
# While rsyslogd runs, a link of A is exchanged: first from A's own file to a
# secret one, then to another own file. The arrival of that last file proves
# that the exchange has been processed. A file is then created in a directory
# that is reached via a link whose target ends with a slash; it arrives only if
# the directory itself was opened and is watched.
# Then a link of A leads to a file that still belongs to root and is given to A
# later, as logrotate does. The owner is changed only after another file, which
# was created after the link and sorts behind it, has arrived: imfile handles
# events and (with sortFiles="on") directory entries in this order, so it has
# refused the link by then.
# No event reports the change of the owner, so the file arrives only if imfile
# checks the link again on its own. imfile reports a link two seconds after the
# first refusal at the earliest, so no message about it is allowed if the owner
# was changed before that. On a slower system the message is correct.
# Success means: every allowed text arrived, no secret text did, each refused
# link was reported exactly once although the directories were scanned several
# times, and many refused links at once give only a few messages. This is done in
# inotify mode with the parameter and in polling mode with the strict default.
# If an administrator corrects the owner after the report, the file must arrive
# without another event or a restart.
# The errors must name the input, the link, both owners, the reason and the
# solutions.
# By default, all links are followed as in older versions, and one warning with
# the same information is given for a link that strict would refuse, but none for
# other links. A link whose target gets its owner a moment later must not be
# reported. It is checked two seconds after it was found; the warning about
# a link that was created after it proves that this time is over. New links are
# moved into place, so that they have their final owner when imfile finds them.
# With followForeignSymlinks="on" and with backward-compatible defaults, links
# are followed without a message.
# Needs root, because only root can create files for other accounts.
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
if [ "$(id -u)" != "0" ]; then
	echo "test requires root"
	skip_test
fi
A=65531
B=65532
D="$(pwd -P)/$RSYSLOG_DYNNAME.work" # messages show the resolved directory of a link
W="$D/watched"
T="$D/targets"

# link <owner> <target> <name>
link() {
	ln -s "$2" "$W/$3" && chown_link "$1" "$W/$3" || error_exit 1
}
# file <owner> <text> <path>
file() {
	mkdir -p "$(dirname "$3")"
	echo "$2" > "$3"
	chown "$1" "$3"
	chmod 600 "$3"
}
prepare() {
	rm -rf "$D" "$RSYSLOG_DYNNAME".spool/imfile-state*
	mkdir -p "$W/files" "$W/dirs" "$W/dots" "$T"
	file 0 "secret file" "$T/secret"
	file 0 "secret in directory" "$T/secretdir/in.log"
	file 0 "allowed root link to foreign file" "$T/unused"
	chown $A "$T/unused"
	file $A "allowed own file" "$T/ownfile"
	file 0 "allowed file in own directory" "$T/owndir/in.log"
	chown $A "$T/owndir"
	mkdir -p "$T/slashdir"
	chown $A "$T/slashdir"
	file $A "allowed before exchange" "$T/before"
	file $A "allowed after exchange" "$T/after"
	file 0 "allowed root chain" "$T/rootfile"
	ln -s "$T/secret" "$T/rootlink"
	ln -s "$T/rootfile" "$T/rootlink2"
	ln -s "$T/ownfile" "$T/ownlink"
	chown_link $B "$T/ownlink"
}
writecfg() {
	generate_conf
	add_conf '
global(processInternalMessages="on" workDirectory="'$RSYSLOG_DYNNAME'.spool" '"$2"')
module(load="../plugins/imfile/.libs/imfile" sortFiles="on" '"$1"')
input(type="imfile" File="'$W'/files/*.log" Tag="file:" ruleset="files")
input(type="imfile" File="'$W'/dirs/*/in.log" Tag="file:" ruleset="files")
input(type="imfile" File="'$W'/dots/*/../in.log" Tag="file:" ruleset="files")
input(type="imfile" File="'$W'/dots/*/sub/../in.log" Tag="file:" ruleset="files")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="files") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
action(type="omfile" file="'$RSYSLOG_DYNNAME'.messages" template="outfmt")
'
}

strict='global(compatibility.defaults.secure="strict")'
solutions="To solve this, do one of the following: (1) configure the real path in File instead of the link; (2) make"
for mode in inotify polling; do
	prepare
	rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.messages"
	link $A "$T/secret" "files/refused-file.log"
	link $A "$T/secretdir" dirs/refused-dir
	link $A "$T/secretdir/" dirs/refused-slash
	link $A "$T/rootlink" "files/refused-chain.log"
	link $A "$T/ownlink" "files/refused-third.log"
	link $A "/proc/self/root$T/secret" "files/refused-proc.log"
	mkdir "$T/secretdir/ofA"
	chown $A "$T/secretdir/ofA"
	link $A "$T/secretdir/ofA" dots/refused-parent
	# the same via a link of root to an absolute path in A's directory
	mkdir "$T/secretdir/public"
	link 0 "$T/secretdir/public" "../targets/secretdir/ofA/sub"
	link 0 "$T/secret" "../targets/hardlinked"
	refused="files/refused-file.log dirs/refused-dir dirs/refused-slash files/refused-chain.log"
	refused="$refused files/refused-third.log files/refused-proc.log dots/refused-parent"
	if ln "$T/hardlinked" "$W/files/refused-names.log" 2>/dev/null; then
		refused="$refused files/refused-names.log"
	fi
	# B's own link, moved into view under a second name: the owners match, but not the names
	file $B "secret file of B" "$T/bfile"
	link $B "$T/bfile" "../targets/blink"
	if ln "$T/blink" "$W/files/refused-bnames.log" 2>/dev/null; then
		refused="$refused files/refused-bnames.log"
	fi
	link 0 "$T/unused" "files/root-to-foreign.log"
	link $A "$T/ownfile" "files/own.log"
	link $A "../../targets/owndir" dirs/own-dir
	link $A "$T/slashdir/" dirs/own-slash
	link 0 "$T/rootlink2" "files/root-chain.log"
	link $A "$T/before" "files/exchanged.log"
	if [ $mode = inotify ]; then
		reason='module parameter followForeignSymlinks="off"'
		writecfg 'mode="inotify" followForeignSymlinks="off"'
	else
		reason="$strict"
		writecfg 'mode="polling" pollingInterval="1"' 'compatibility.defaults.secure="strict"'
	fi
	startup
	content_check_with_count "allowed" 5 30
	link $A "$T/secret" new-secret
	mv -T "$W/new-secret" "$W/files/exchanged.log"
	# the refusal is reported by the input before it goes on
	wait_content "'$W/files/exchanged.log' is not monitored" "$RSYSLOG_DYNNAME.messages"
	link $A "$T/after" new-after
	mv -T "$W/new-after" "$W/files/exchanged.log"
	content_check_with_count "allowed after exchange" 1 30
	file 0 "allowed file behind slash" "$T/slashdir/in.log"
	content_check_with_count "allowed file behind slash" 1 30
	file 0 "allowed late owner" "$T/late"
	link $A "$T/late" new-late
	late_start=$(date +%s)
	mv -T "$W/new-late" "$W/files/late.log"
	file 0 "allowed probe" "$W/files/probe.log"
	timeoutend=$((late_start + TB_TEST_TIMEOUT))
	while ! grep -q "allowed probe" "$RSYSLOG_OUT_LOG"; do
		[ "$(date +%s)" -lt $timeoutend ] || error_exit 1 "probe.log did not arrive"
		$TESTTOOL_DIR/msleep 20
	done
	check_not_present "allowed late owner" "$RSYSLOG_OUT_LOG"
	chown $A "$T/late"
	late_end=$(date +%s)
	content_check_with_count "allowed late owner" 1 30
	shutdown_when_empty
	wait_shutdown
	check_not_present "secret" "$RSYSLOG_OUT_LOG"
	content_count_check "allowed" 9 "$RSYSLOG_OUT_LOG"
	if [ $((late_end - late_start)) -lt 2 ]; then
		check_not_present "late.log" "$RSYSLOG_DYNNAME.messages"
	fi
	nrefused=0
	for name in $refused files/exchanged.log; do
		content_count_check "symbolic link '$W/$name' belongs to user id" 1 "$RSYSLOG_DYNNAME.messages"
		nrefused=$((nrefused + 1))
	done
	if [ $((late_end - late_start)) -lt 2 ]; then
		content_count_check "The link is refused because of $reason. $solutions" $nrefused "$RSYSLOG_DYNNAME.messages"
	fi
	content_count_check "'$W/files/refused-file.log' is not monitored (input(type=\"imfile\" file=\"$W/files/*.log\")):\
 symbolic link '$W/files/refused-file.log' belongs to user id $A, but its target to user id 0" 1 "$RSYSLOG_DYNNAME.messages"
	content_check 'set module(load="imfile" followForeignSymlinks="on")' "$RSYSLOG_DYNNAME.messages"
done

# many refused links: the number of messages is limited
prepare
rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.messages"
for i in $(seq 1 60); do
	link $A "$T/secret" "files/many$i.log"
done
link $A "$T/ownfile" "files/own.log"
writecfg 'mode="inotify" followForeignSymlinks="off"'
startup
content_check_with_count "allowed" 1 30
wait_content "more symbolic links" "$RSYSLOG_DYNNAME.messages"
check_not_present "secret" "$RSYSLOG_OUT_LOG"
chown $A "$T/secret"
wait_content "secret file" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
content_count_check "is not monitored (input" 10 "$RSYSLOG_DYNNAME.messages"
content_count_check "more symbolic links" 1 "$RSYSLOG_DYNNAME.messages"

# the default: follow and warn
prepare
rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.messages"
link $A "$T/secret" "files/file.log"
link $A "$T/ownfile" "files/own.log"
link 0 "$T/unused" "files/root.log"
writecfg 'mode="inotify"'
startup
content_check_with_count "secret file" 1 30
content_check_with_count "allowed" 2 30
file 0 "late owner" "$T/late"
late_start=$(date +%s)
link $A "$T/late" new-late
mv -T "$W/new-late" "$W/files/late.log"
content_check_with_count "late owner" 1 30
chown $A "$T/late"
late_end=$(date +%s)
file 0 "last" "$T/last"
link $A "$T/last" new-last
mv -T "$W/new-last" "$W/files/last.log"
wait_content "'$W/files/last.log' is monitored" "$RSYSLOG_DYNNAME.messages"
shutdown_when_empty
wait_shutdown
if [ $((late_end - late_start)) -lt 2 ]; then
	check_not_present "late.log" "$RSYSLOG_DYNNAME.messages"
	content_count_check "but $strict refuses it. $solutions" 2 "$RSYSLOG_DYNNAME.messages"
fi
content_count_check "via symbolic link '$W/files/file.log', which belongs to user id $A, but its target to user id 0" 1 \
	"$RSYSLOG_DYNNAME.messages"

# the old behavior without a message
for how in param global; do
	prepare
	rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.messages"
	link $A "$T/secret" "files/file.log"
	if [ $how = param ]; then
		writecfg 'followForeignSymlinks="on"'
	else
		writecfg '' 'compatibility.defaults.secure="backward-compatible"'
	fi
	startup
	content_check_with_count "secret file" 1 30
	shutdown_when_empty
	wait_shutdown
	check_not_present "symbolic link '" "$RSYSLOG_DYNNAME.messages"
done
rm -rf "$D"
exit_test
