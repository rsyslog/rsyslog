#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# An output in $/ is refused at configuration: the module only writes an
# output that does not exist yet, which it cannot guarantee for a variable
# shared by all workers.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")

action(type="mmjsontransform" input="$!" output="$/glob")
'

startup
shutdown_when_empty
wait_shutdown
content_check "mmjsontransform: output '\$/glob' is a global variable, which is not supported" "$RSYSLOG_DYNNAME.started"
exit_test
