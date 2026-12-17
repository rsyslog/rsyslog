#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# Basic functional test for the mmlua action module: luaFile returns the
# function called for each message, which reads/modifies the message through
# the rs API (rs.get / rs.set / rs.unset / rs.null), and its outcome sets
# $parsesuccess.
# added 2026-07-20 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the values the function read and set, and $parsesuccess for each
# outcome, written to the output file.
. ${srcdir:=.}/diag.sh init

luadir="$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir"
cat > "$luadir/enrich.lua" <<'LUAEOF'
-- the rs API is there at load time, without a message to read
assert(rs.get and rs.set and rs.unset and rs.debug and rs.null, "rs API missing at load")
assert(rs.get("$msg") == nil, "rs.get() at load should return nil")
return function()
    local ip = rs.get("$!src!ip")
    rs.set("$!enriched", "yes")
    rs.set("$.tmp", 42)
    -- reads from each tree, of a whole tree and of a core property
    rs.set("$!reads", rs.get("$.tmp") .. "," .. rs.get("$/g") .. "," .. rs.get("$.").tmp
        .. "," .. rs.get("$!src").ip .. "," .. rs.get("$programname"))
    rs.set("$!ipcopy", ip)
    rs.set("$!nul", rs.null)
    rs.unset("$!secret")
    -- core message properties
    rs.set("$hostname", "newhost")
    rs.set("$syslogseverity", 3)
    rs.set("$msg", "rewritten by lua")
    -- a null/nil value on a core property is ignored (cannot be unset): $msg
    -- and $hostname keep their previous values (checked below)
    rs.set("$msg", rs.null)
    rs.set("$hostname", nil)
    -- multi-set several core properties at once via bare "$" (mmexternal model)
    rs.set("$", { procid = "999", msgid = "MID42" })
    -- no return -> success ($parsesuccess == OK)
end
LUAEOF
cat > "$luadir/fail.lua" <<'LUAEOF'
return function()
    return false
end
LUAEOF
cat > "$luadir/noop.lua" <<'LUAEOF'
return function()
end
LUAEOF
cat > "$luadir/notfunc.lua" <<'LUAEOF'
return 42
LUAEOF

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="enriched=%$!enriched% ipcopy=%$!ipcopy% tmp=%$.tmp% secret=[%$!secret%] ps=%parsesuccess% host=%hostname% sev=%syslogseverity% newmsg=%msg% procid=%procid% msgid=%msgid% tree=%$!%\n")
template(name="outfmt2" type="string" string="ps2=%parsesuccess%\n")
template(name="outfmt3" type="string" string="ps3=%parsesuccess%\n")

if ($msg contains "msgnum:") then {
    set $!src!ip = "1.2.3.4";
    set $!secret = "hush";
    set $/g = "gv";
    # an absolute luaFile, then relative ones, found in luaPath
    action(type="mmlua" luaFile="'$PWD/$luadir'/enrich.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    action(type="mmlua" luaPath="'$luadir'" luaFile="fail.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt2")
    # a luaFile that does not return a function reports a failure, even
    # after a success
    action(type="mmlua" luaPath="'$luadir'" luaFile="noop.lua")
    action(type="mmlua" luaPath="'$luadir'" luaFile="notfunc.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt3")
}
'
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 3 30
shutdown_when_empty
wait_shutdown

# rs.get/set/unset worked and success -> $parsesuccess == OK
content_check "enriched=yes ipcopy=1.2.3.4 tmp=42 secret=[] ps=OK"
# rs.set(x, rs.null) yields a JSON null (key present), distinct from rs.unset
content_check '"nul": null'
# rs.get on $., $/, a whole tree, a $! sub-tree and a core property
content_check '"reads": "42,gv,42,1.2.3.4,tag"'
# rs.set on core message properties (string + numeric)
content_check "host=newhost sev=3 newmsg=rewritten by lua"
# rs.set("$", {...}) sets several core properties in one call
content_check "procid=999 msgid=MID42"
content_check "ps2=FAIL"
content_check "ps3=FAIL"
rm -rf "$luadir"
exit_test
