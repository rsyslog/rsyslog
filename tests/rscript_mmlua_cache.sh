#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua source cache: the sources read by the check at config load are the
# ones the workers run, even if the files change on disk afterwards. A
# require() called inside the function reads its file at its first call. A
# lua module is loaded in text mode: a precompiled one is refused. As with
# lua's own loader, a UTF-8 BOM and a first line starting with '#' are
# skipped, without changing the line numbers. A script that failed the
# check stays failed, even if fixed before the first message, until a HUP
# loads it.
# added 2026-12-17 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the output shows the version of each file read at config load and
# FAIL for the script that failed its check; rsyslogd -N1 refuses the
# precompiled module and gives the right line of an error after a '#' line.
. ${srcdir:=.}/diag.sh init

luadir="$PWD/$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir"
printf '\357\273\277#!/usr/bin/env lua\n' > "$luadir/main.lua"
cat >> "$luadir/main.lua" <<'LUAEOF'
local lib = require("lib")
return function()
    rs.set("$!v", lib.v .. "," .. require("late").v)
end
LUAEOF
printf '#!/usr/bin/env lua\nreturn { v = "lib1" }\n' > "$luadir/lib.lua"
echo 'return require("binary")' > "$luadir/usebin.lua"
printf '\033Lua' > "$luadir/binary.lua"
printf '#!/usr/bin/env lua\nreturn function() end end\n' > "$luadir/lineno.lua"
echo 'return function() rs.set("$!v", "fixed") end end' > "$luadir/broken.lua"

cat > "$RSYSLOG_DYNNAME.bin.conf" <<CONFEOF
module(load="../contrib/mmlua/.libs/mmlua")
action(type="mmlua" luaPath="$luadir" luaFile="usebin.lua")
action(type="mmlua" luaPath="$luadir" luaFile="lineno.lua")
CONFEOF
if ../tools/rsyslogd -C -N1 -M"$RSYSLOG_MODDIR" -f "$RSYSLOG_DYNNAME.bin.conf" > "$RSYSLOG_DYNNAME.bin.log" 2>&1; then
    echo "FAIL: a precompiled module was accepted"
    error_exit 1
fi
content_check "attempt to load a binary chunk" "$RSYSLOG_DYNNAME.bin.log"
content_check "lineno.lua:2: " "$RSYSLOG_DYNNAME.bin.log"

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="%$!v%|%parsesuccess%\n")

if ($msg contains "msgnum:") then {
    action(type="mmlua" luaPath="'$luadir'" luaFile="main.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
    unset $!;
    action(type="mmlua" luaPath="'$luadir'" luaFile="broken.lua")
    action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt")
}
if ($msg contains "failed their check") then {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.err.log")
}
'
startup
# the workers build their states at the first message, after these changes
echo 'return function() rs.set("$!v", "changed") end' > "$luadir/main.lua"
echo 'return { v = "lib2" }' > "$luadir/lib.lua"
printf '\357\273\277#!/usr/bin/env lua\nreturn { v = "late" }\n' > "$luadir/late.lua"
echo 'return function() rs.set("$!v", "fixed") end' > "$luadir/broken.lua"
injectmsg 0 1
wait_file_lines "$RSYSLOG2_OUT_LOG" 1 30
issue_HUP
injectmsg 1 1
wait_file_lines "$RSYSLOG2_OUT_LOG" 2 30
shutdown_when_empty
wait_shutdown

content_check "lib1,late|OK"
content_check "fix them, then send HUP or restart rsyslog" "$RSYSLOG_DYNNAME.err.log"
export EXPECTED='|FAIL
fixed|OK'
cmp_exact "$RSYSLOG2_OUT_LOG"
rm -rf "$luadir"
exit_test
