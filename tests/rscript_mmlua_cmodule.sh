#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# Regression test for luacommon promoting liblua into the process-global symbol
# scope: a lua C extension module (luaprobe.so, deliberately not linked against
# liblua -- exactly like cjson) must load via require() from a mmlua script.
# Before the fix this failed with "undefined symbol: lua_checkstack" because
# rsyslog dlopen()s its modules with RTLD_LOCAL.
# added 2026-08-07 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the output holds the value returned by the C module.
. ${srcdir:=.}/diag.sh init

luadir="$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir"
cat > "$luadir/f.lua" <<'LUAEOF'
return function()
    local ok, mod = pcall(require, "luaprobe")
    rs.set("$!probe", ok and mod.ping() or ("ERR:" .. tostring(mod)))
end
LUAEOF

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="probe=%$!probe%\n")

if ($msg contains "msgnum:") then {
    # luaprobe.so is built as a test artifact in ./.libs by tests/Makefile.am
    action(type="mmlua" luaPath="'$luadir'" luaCPath="'$PWD'/.libs" luaFile="f.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 1 30
shutdown_when_empty
wait_shutdown

# require() loaded the liblua-less C module and called into it -> lua_* symbols
# resolved from the global scope.
content_check "probe=pong"
rm -rf "$luadir"
exit_test
