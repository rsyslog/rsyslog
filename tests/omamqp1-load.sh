#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# omamqp1 calls into qpid-proton, so the module has to be linked against it.
# Without the library on its link line the module records no DT_NEEDED entry
# for it and dlopen(RTLD_NOW) fails with an undefined pn_* symbol.
# Oracle: rsyslogd loads the module under abortOnUncleanConfig, which makes a
# failed module load abort startup, and shuts down cleanly. No AMQP broker is
# needed: omamqp1 connects only for a configured action, and there is none.
. ${srcdir:=.}/diag.sh init
require_plugin omamqp1 ../contrib/omamqp1

generate_conf
add_conf '
global(abortOnUncleanConfig="on")
module(load="../contrib/omamqp1/.libs/omamqp1")
'
startup
shutdown_when_empty
wait_shutdown
exit_test
