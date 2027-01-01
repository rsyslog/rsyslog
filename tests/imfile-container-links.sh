#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check that the rule for symbolic links (module parameter
# followForeignSymlinks="off", as in strict mode) does not get in the way of the
# log directories of container engines. These consist of links:
# - Kubernetes with containerd: containers/<name>.log -> pods/<pod>/<ctr>/0.log
# - Kubernetes with Docker: the same, and 0.log is a link to the file that
#   Docker writes, docker/<id>/<id>-json.log
# The test builds both, then does what the engines do while rsyslogd runs: a log
# file is renamed and created again (rotation, for both layouts), and a container
# is restarted, so that a new file 1.log appears and the link in containers/ is
# replaced by one that leads there.
# After each step one line is written and must arrive before the next step
# starts, so a file that is not followed any more makes the test fail by timeout.
# At the end, all lines must be there exactly once, and no link may have been
# refused. The test runs with everything owned by the current user and, if this
# is root, a second time with everything owned by another account while rsyslogd
# runs as root, as with an engine in rootless mode.
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
D="$PWD/$RSYSLOG_DYNNAME.work"

# say <file> <text>: write a line as the engine would, then wait for it
say() {
	echo "line $2 end" >> "$1"
	chown -R -h "$owner" "$D"
	content_check_with_count "line $2 end" 1 30
}
run() {
	owner=$1
	rm -rf "$D" "$RSYSLOG_DYNNAME".spool/imfile-state*
	rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.messages"
	mkdir -p "$D/containers" "$D/pods/ns_web/web" "$D/pods/ns_db/db" "$D/docker/abc"
	: > "$D/pods/ns_web/web/0.log"
	: > "$D/docker/abc/abc-json.log"
	ln -s "$D/docker/abc/abc-json.log" "$D/pods/ns_db/db/0.log"
	ln -s "$D/pods/ns_web/web/0.log" "$D/containers/web.log"
	ln -s "$D/pods/ns_db/db/0.log" "$D/containers/db.log"
	chown -R -h "$owner" "$D"
	generate_conf
	add_conf '
global(processInternalMessages="on" workDirectory="'$RSYSLOG_DYNNAME'.spool")
module(load="../plugins/imfile/.libs/imfile" followForeignSymlinks="off")
input(type="imfile" File="'$D'/containers/*.log" Tag="file:" ruleset="files")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="files") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
action(type="omfile" file="'$RSYSLOG_DYNNAME'.messages" template="outfmt")
'
	startup
	say "$D/pods/ns_web/web/0.log" "web start"
	say "$D/docker/abc/abc-json.log" "db start"

	mv "$D/pods/ns_web/web/0.log" "$D/pods/ns_web/web/0.log.20261230"
	say "$D/pods/ns_web/web/0.log" "web rotated"
	mv "$D/docker/abc/abc-json.log" "$D/docker/abc/abc-json.log.1"
	say "$D/docker/abc/abc-json.log" "db rotated"

	: > "$D/pods/ns_web/web/1.log"
	ln -s "$D/pods/ns_web/web/1.log" "$D/containers/new.tmp"
	chown -R -h "$owner" "$D"
	mv "$D/containers/new.tmp" "$D/containers/web.log"
	say "$D/pods/ns_web/web/1.log" "web restarted"

	shutdown_when_empty
	wait_shutdown
	content_count_check "line " 5
	check_not_present "is not monitored" "$RSYSLOG_DYNNAME.messages"
}
run "$(id -u)"
if [ "$(id -u)" = "0" ]; then
	run 65531
fi
rm -rf "$D"
exit_test
