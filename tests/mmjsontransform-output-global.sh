#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# An output in $/ is refused at configuration without overwriteOnConflict:
# the module would only write an output that does not exist yet, which it
# cannot guarantee for a variable shared by all workers. With the option,
# the output is replaced.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")

template(name="outfmt" type="string" string="%$/%\n")

if $msg contains "msgnum:" then {
	set $!in!a.b = 1;
	action(type="mmjsontransform" input="$!in" output="$/refused")
	action(type="mmjsontransform" input="$!in" output="$/glob" overwriteOnConflict="on")
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "glob": { "a": { "b": 1 } } }
{ "glob": { "a": { "b": 1 } } }'
cmp_exact
content_check "mmjsontransform: output '\$/refused' is a global variable, which is only supported with" "$RSYSLOG_DYNNAME.started"
exit_test
