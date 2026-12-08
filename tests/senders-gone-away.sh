#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# Regression test for the sender-tracking expiry sweep
# (GHSA-r8cr-g3xm-rvg2, OSS scan ANT-2026-SDEP67QW).
#
# Intent: with senders.keeptrack="on", the janitor calls
# checkGoneAwaySenders(), which removed expired senders with
# hashtable_remove() while iterating the same table. The iterator then
# advanced through the freed entry (use-after-free) and the per-sender
# record was never freed (leak). The fix removes through the iterator and
# frees the record.
#
# Setup: imtcp with sender tracking, a 1 second sender timeout and the
# shortest janitor interval (1 minute; the unit is minutes, so this test
# necessarily runs a bit over one minute). One message registers the
# sender (127.0.0.1, logged under its resolved name).
# Oracle: the janitor logs "removing sender ... from connection table"
# (waited for with wait_content, no fixed sleep). A second message after
# the sweep must still be delivered, proving the table is usable after
# removal. The valgrind variant (senders-gone-away-vg.sh) turns the
# invalid read and the leaked record of the old code into a failure.
. ${srcdir:=.}/diag.sh init
export TB_TEST_TIMEOUT=180
generate_conf
add_conf '
global(senders.keeptrack="on" senders.timeoutAfter="1"
       senders.reportGoneAway="on" janitor.interval="1")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "removing sender" then
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt")
if $msg contains "msgnum:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
tcpflood -m1
wait_content "from connection table, last seen at" "$RSYSLOG2_OUT_LOG"
tcpflood -m1 -i1
shutdown_when_empty
wait_shutdown
content_count_check "msgnum:" 2
exit_test
