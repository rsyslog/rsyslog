#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua reload on HUP: the scripts and the modules they require are read
# again and checked, then each worker rebuilds its state at its next
# message. When the new scripts fail the check, the previous ones are kept.
# With reloadOnHUP="off", a HUP leaves the scripts and the states as they
# are.
# added 2026-12-17 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the version of the module and the call count that each message
# reports, before and after each HUP, for both actions.
. ${srcdir:=.}/diag.sh init

luadir="$PWD/$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir"
cat > "$luadir/main.lua" <<'LUAEOF'
local lib = require("lib")
local n = 0
return function()
    n = n + 1
    rs.set("$!v", lib.v .. "," .. n)
end
LUAEOF
echo 'return { v = "v1" }' > "$luadir/lib.lua"

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="%$!v%|%parsesuccess%\n")

if ($msg contains "msgnum:") then {
    action(type="mmlua" luaPath="'$luadir'" luaFile="main.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath="'$luadir'" luaFile="main.lua" reloadOnHUP="off")
    action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 2
wait_file_lines "$RSYSLOG_OUT_LOG" 2 30
# a changed module is read again, and the state starts afresh
echo 'return { v = "v2" }' > "$luadir/lib.lua"
issue_HUP
injectmsg 2 1
wait_file_lines "$RSYSLOG_OUT_LOG" 3 30
# a script that fails the check is not used: the previous one goes on
echo 'return function() rs.set("$!v", "broken") end end' > "$luadir/main.lua"
issue_HUP
injectmsg 3 1
wait_file_lines "$RSYSLOG_OUT_LOG" 4 30
shutdown_when_empty
wait_shutdown

export EXPECTED='v1,1|OK
v1,2|OK
v2,1|OK
v2,2|OK'
cmp_exact
export EXPECTED='v1,1|OK
v1,2|OK
v1,3|OK
v1,4|OK'
cmp_exact "$RSYSLOG2_OUT_LOG"
rm -rf "$luadir"
exit_test
