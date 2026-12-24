#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua reload on HUP while workers run Lua: two workers of the action are
# held inside a call of the first script version, each one waiting for a
# file that the test creates only once the HUP has completed. The reload
# therefore runs while both calls are in progress. Each call then finishes
# with the version it started with, and the next messages use the new one.
# After the HUP, each call requires a module not loaded yet, so the searcher
# runs once the old sources are freed.
# Oracle: messages 0 and 1, held during the HUP, carry v1; the 20 messages
# sent after it carry v2; no call timed out.
. ${srcdir:=.}/diag.sh init

luadir="$PWD/$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir"
cat > "$luadir/busy.lua" <<LUAEOF
local dir = "$luadir"
return function()
    local n = tonumber(rs.get("\$msg"):match("msgnum:(%d+)"))
    rs.set("\$!n", n)
    if n < 2 then
        io.open(dir .. "/inside." .. n, "w"):write("in"):close()
        local start = os.time()
        while true do
            local f = io.open(dir .. "/go")
            if f then f:close() break end
            if os.time() - start > 60 then rs.set("\$!timeout", true) break end
        end
    end
    rs.set("\$!v", require("late"))
end
LUAEOF
echo 'return "v1"' > "$luadir/late.lua"

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="%$!n%|%$!v%|%$!timeout%\n")

ruleset(name="busy" queue.type="LinkedList" queue.workerThreads="2"
        queue.workerThreadMinimumMessages="1" queue.dequeueBatchSize="1") {
    action(type="mmlua" luaPath="'$luadir'" luaFile="busy.lua" luaSafeEnv="off")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
if ($msg contains "msgnum:") then {
    call busy
}
'
startup
injectmsg 0 2
wait_file_exists "$luadir/inside.0"
wait_file_exists "$luadir/inside.1"
# both workers are now inside a call of v1: reload while they run
cat > "$luadir/busy.lua" <<'LUAEOF'
return function()
    rs.set("$!n", tonumber(rs.get("$msg"):match("msgnum:(%d+)")))
    rs.set("$!v", "v2")
end
LUAEOF
issue_HUP
touch "$luadir/go"
injectmsg 2 20
wait_file_lines "$RSYSLOG_OUT_LOG" 22 30
shutdown_when_empty
wait_shutdown

if ! grep -qx '0|v1|' "$RSYSLOG_OUT_LOG" || ! grep -qx '1|v1|' "$RSYSLOG_OUT_LOG" ||
    [ "$(grep -c '^[0-9]*|v2|$' "$RSYSLOG_OUT_LOG")" != 20 ]; then
    echo "FAIL: expected v1 for messages 0 and 1, v2 for the 20 others, no timeout"
    cat "$RSYSLOG_OUT_LOG"
    error_exit 1
fi
rm -rf "$luadir"
exit_test
