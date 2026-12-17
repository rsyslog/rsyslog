#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua luaSafeEnv: on by default, the state has no io and no debug, an os
# reduced to the clock functions, no base functions that load code, print
# or drive the garbage collector, no string.dump, and no package table, but
# require() still works. Once luaFile is loaded, creating a global is an
# error, while the existing globals can still be changed. With
# luaSafeEnv="off", the full standard library is opened.
# added 2026-08-06 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the functions the script finds, written to the output file, and
# the error that the errorfile holds for a new global.
. ${srcdir:=.}/diag.sh init

luadir="$RSYSLOG_DYNNAME.luadir"
errorfile="$RSYSLOG_DYNNAME.errorfile"
rm -rf "$luadir"
mkdir -p "$luadir"
echo 'return { v = "mod" }' > "$luadir/mod.lua"
cat > "$luadir/env.lua" <<'LUAEOF'
local mod = require("mod")
-- warn() is left out: Lua 5.3 does not have it
local names = { "io", "debug", "package", "dofile", "loadfile", "load", "print",
                "collectgarbage", "string.dump", "os.execute", "os.getenv",
                "os.exit", "os.remove", "os.time", "os.date", "os.clock",
                "os.difftime", "require" }
local function lookup(name)
    local v = _G
    for part in name:gmatch("[^.]+") do
        if type(v) ~= "table" then return nil end
        v = v[part]
    end
    return v
end
counter = 0 -- a global created at load time
return function()
    local present = {}
    for _, name in ipairs(names) do
        if lookup(name) ~= nil then present[#present + 1] = name end
    end
    counter = counter + 1
    rs.set("$!present", table.concat(present, ","))
    rs.set("$!mod", mod.v .. "," .. counter)
    rs.set("$!mt", tostring(getmetatable(_G)))
    rs.set("$!setmt", tostring(pcall(setmetatable, _G, {})))
end
LUAEOF
cat > "$luadir/newglobal.lua" <<'LUAEOF'
return function()
    forgotten = 1
end
LUAEOF

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="%$!present%|%$!mod%|%$!mt%|%$!setmt%|%parsesuccess%\n")

if ($msg contains "msgnum:") then {
    action(type="mmlua" luaPath="'$luadir'" luaFile="env.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath="'$luadir'" luaFile="env.lua" luaSafeEnv="off")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath="'$luadir'" luaFile="newglobal.lua" errorFile="'$errorfile'")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath="'$luadir'" luaFile="newglobal.lua" luaSafeEnv="off")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 4 30
shutdown_when_empty
wait_shutdown

export EXPECTED='os.time,os.date,os.clock,os.difftime,require|mod,1|false|false|OK
io,debug,package,dofile,loadfile,load,print,collectgarbage,string.dump,os.execute,os.getenv,os.exit,os.remove,os.time,os.date,os.clock,os.difftime,require|mod,1|nil|true|OK
||||FAIL
||||OK'
cmp_exact
content_check "newglobal.lua:2: assignment to undeclared global 'forgotten'" "$errorfile"
rm -rf "$luadir" "$errorfile"
exit_test
