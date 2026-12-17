#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua search paths: luaPath builds package.path (first directory wins, so a
# module can be overridden), luaCPath builds package.cpath, both are empty
# when not set, ";;" stands for Lua's compiled default, and LUA_PATH from the
# environment is ignored. A relative luaFile is searched in luaPath, and a
# luaFile that cannot be loaded fails the config check, and makes every
# message FAIL at run time.
# added 2026-12-17 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: package.path and package.cpath as the function reads them, the
# module that require() loads, and the exit code of rsyslogd -N1 for each
# bad setting.
. ${srcdir:=.}/diag.sh init

luadir="$PWD/$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir/etc" "$luadir/opt/pkg"
echo 'return { who = "etc" }' > "$luadir/etc/lib.lua"
echo 'return { who = "opt" }' > "$luadir/opt/lib.lua"
echo 'return { who = "opt-only" }' > "$luadir/opt/only.lua"
echo 'return { who = "init" }' > "$luadir/opt/pkg/init.lua"
cat > "$luadir/opt/main.lua" <<'LUAEOF'
local lib, only, pkg = require("lib"), require("only"), require("pkg")
return function()
    rs.set("$!who", lib.who .. "," .. only.who .. "," .. pkg.who)
    rs.set("$!path", package.path)
    rs.set("$!cpath", package.cpath)
end
LUAEOF
cat > "$luadir/opt/paths.lua" <<'LUAEOF'
return function()
    rs.set("$!path", package.path)
    rs.set("$!cpath", package.cpath)
end
LUAEOF
echo 'require("nosuchmodule") return function() end' > "$luadir/opt/badreq.lua"
# a binary chunk is refused: luaFile is loaded in text mode
printf '\033Lua' > "$luadir/opt/binary.lua"

# config errors and luaFile errors, found by a config check
check_conf_error() {
    cat > "$RSYSLOG_DYNNAME.bad.conf" <<CONFEOF
module(load="../contrib/mmlua/.libs/mmlua")
action(type="mmlua" $1)
CONFEOF
    if ../tools/rsyslogd -C -N1 -M"$RSYSLOG_MODDIR" -f "$RSYSLOG_DYNNAME.bad.conf" > "$RSYSLOG_DYNNAME.bad.log" 2>&1; then
        echo "FAIL: config check passed with: $1"
        error_exit 1
    fi
    content_check "$2" "$RSYSLOG_DYNNAME.bad.log"
}
check_conf_error 'luaFile="main.lua"' "luaFile 'main.lua' is a relative path"
check_conf_error 'luaPath=["/a;b"] luaFile="main.lua"' "luaPath: invalid directory '/a;b'"
check_conf_error 'luaCPath="/a?" luaFile="/x.lua"' "luaCPath: invalid directory '/a?'"
# luaFile is checked at config load: an error fails the config check
check_conf_error "luaPath=\"$luadir/etc\" luaFile=\"main.lua\"" "luaFile 'main.lua' not found in luaPath"
check_conf_error "luaPath=\"$luadir/opt\" luaFile=\"badreq.lua\"" "module 'nosuchmodule' not found"
check_conf_error "luaPath=\"$luadir/opt\" luaFile=\"binary.lua\"" "attempt to load a binary chunk"
echo 'return 42' > "$luadir/opt/notfunc.lua"
check_conf_error "luaPath=\"$luadir/opt\" luaFile=\"notfunc.lua\"" "returned a number, not a function"
cat > "$RSYSLOG_DYNNAME.good.conf" <<CONFEOF
module(load="../contrib/mmlua/.libs/mmlua")
action(type="mmlua" luaPath=["$luadir/etc", "$luadir/opt"] luaFile="main.lua")
CONFEOF
if ! ../tools/rsyslogd -C -N1 -M"$RSYSLOG_MODDIR" -f "$RSYSLOG_DYNNAME.good.conf" > "$RSYSLOG_DYNNAME.good.log" 2>&1; then
    echo "FAIL: config check failed on a valid luaFile"
    cat "$RSYSLOG_DYNNAME.good.log"
    error_exit 1
fi

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="%$!who%|%$!path%|%$!cpath%|%parsesuccess%\n")

if ($msg contains "msgnum:") then {
    # luaSafeEnv hides package: off to read package.path and package.cpath
    action(type="mmlua" luaPath=["'$luadir'/etc", "'$luadir'/opt"] luaFile="main.lua"
           luaSafeEnv="off")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath=["'$luadir'/opt", ";;"] luaCPath=[";;", "/c"] luaFile="paths.lua"
           luaSafeEnv="off")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath="'$luadir'/etc" luaFile="main.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    action(type="mmlua" luaPath="'$luadir'/opt" luaFile="badreq.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    action(type="mmlua" luaPath="'$luadir'/opt" luaFile="binary.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
export LUA_PATH="/from-env/?.lua" LUA_PATH_5_4="/from-env/?.lua" LUA_PATH_5_5="/from-env/?.lua"
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 5 30
shutdown_when_empty
wait_shutdown

# etc overrides lib.lua; only.lua and pkg/init.lua come from opt; cpath empty
content_check "etc,opt-only,init|$luadir/etc/?.lua;$luadir/etc/?/init.lua;$luadir/opt/?.lua;$luadir/opt/?/init.lua||OK"
# ";;" gives Lua's default, which never comes from the environment
content_check "|$luadir/opt/?.lua;$luadir/opt/?/init.lua;/"
content_check ";/c/?.so|OK"
if grep -q "from-env" "$RSYSLOG_OUT_LOG"; then
    echo "FAIL: LUA_PATH from the environment was used"
    cat "$RSYSLOG_OUT_LOG"
    error_exit 1
fi
# main.lua is not in etc, a missing module, a binary chunk: FAIL
if [ "$(grep -c '|FAIL$' "$RSYSLOG_OUT_LOG")" != 3 ]; then
    echo "FAIL: expected 3 failed actions"
    cat "$RSYSLOG_OUT_LOG"
    error_exit 1
fi
rm -rf "$luadir"
exit_test
