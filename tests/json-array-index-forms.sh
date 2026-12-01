#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks how "$!name[N]" variable references are resolved: N selects an
# array element (leading zeros allowed); an index past the end, an empty
# or non-numeric index gives an empty value; if "name" is not an array
# member, the whole text "name[N]" is looked up as a literal member name.
# Oracle: one parsed message renders one line that must match exactly.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsonparse/.libs/mmjsonparse")
template(name="outfmt" type="string"
	string="idx1=%$!arr[1]% lead0=%$!arr[01]% past=<%$!arr[2]%> empty=<%$!arr[]%> alpha=<%$!arr[x]%> literal=%$!lit[1]%\n")
action(type="mmjsonparse")
if $parsesuccess == "OK" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
injectmsg_literal '<167>Mar  1 01:00:00 host tag: @cee:{"arr":["a","b"],"lit":"no-array","lit[1]":"literal-member"}'
shutdown_when_empty
wait_shutdown
export EXPECTED='idx1=b lead0=b past=<> empty=<> alpha=<> literal=literal-member'
cmp_exact
exit_test
