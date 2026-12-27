#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# add 2016-11-22 by Pascal Withopf, released under ASL 2.0
# Observe the payload on stdout, reap the daemon and recheck its output.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/omstdout/.libs/omstdout")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="-%msg%-\n")
action(type="omstdout" template="outfmt")

'
startup > $RSYSLOG_OUT_LOG
tcpflood -m1
wait_content "msgnum:00000000:"
shutdown_when_empty
wait_shutdown

grep "msgnum:00000000:"  $RSYSLOG_OUT_LOG > /dev/null
if [ $? -ne 0 ]; then
        echo
        echo "FAIL: expected message not found.  $RSYSLOG_OUT_LOG is:"
        cat $RSYSLOG_OUT_LOG
        error_exit 1
fi

exit_test
