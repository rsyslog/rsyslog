#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that privdrop.group.id="0" is accepted together with
# privdrop.user.id. Group id 0 means "do not change the group", which is
# what happens without the parameter. Before this was accepted, the value 0
# was rejected as "less than one" and the whole global() block was discarded,
# so the user drop configured next to it silently did not happen.
# Oracle: the daemon logs the changed user id (the user drop in the same
# global() block took effect) and no "cannot be less than one" error.
# PRIVDROP_GROUPID0_YAML=1 sets both parameters through the YAML frontend
# instead (used by yaml-privdropuserid-groupid0.sh).
. ${srcdir:=.}/diag.sh init
skip_platform "SunOS"  "This test currently does not work on Solaris."
. $srcdir/privdrop_common.sh
rsyslog_testbench_setup_testuser

generate_conf
if [ "${PRIVDROP_GROUPID0_YAML:-0}" = "1" ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
global:
  privdrop.user.id: "${TESTBENCH_TESTUSER[uid]}"
  privdrop.group.id: "0"
YAMLEOF
	add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
else
	add_conf '
global(privdrop.user.id="'${TESTBENCH_TESTUSER[uid]}'" privdrop.group.id="0")
'
fi
add_conf '
template(name="outfmt" type="list") {
	property(name="msg" compressSpace="on")
	constant(value="\n")
}
action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
shutdown_when_empty
wait_shutdown
check_not_present "cannot be less than one"
content_check --regex "userid.*${TESTBENCH_TESTUSER[uid]}"
exit_test
