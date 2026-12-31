#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# adddd 2018-04-16 by PascalWithopf, released under ASL 2.0
#
# Intent: imrelp accepts messages of 200 KB when maxMessageSize and maxDataSize
# allow them. Oracle: both messages arrive, checked by sequence number.
. ${srcdir:=.}/diag.sh init
generate_conf
hold_listener_port TCPFLOOD_PORT
add_conf '
global(maxMessageSize="214800")
module(load="../plugins/imrelp/.libs/imrelp")
input(type="imrelp" port="'$TCPFLOOD_PORT'" maxdatasize="214800")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
				 file=`echo $RSYSLOG_OUT_LOG`)
'
startup
tcpflood -Trelp-plain -p'$TCPFLOOD_PORT' -m2 -d 204800
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown
seq_check 0 1
exit_test
