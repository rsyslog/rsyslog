#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua conversion of lua tables written with rs.set(): a table with integer
# keys from 1 is an array, its holes becoming nulls, unless it is too sparse;
# rs.null elements are values, not holes, so they all stay; a table with
# string keys is an object; any other key is an error, which gives the
# reason. An empty array read back stays an array, and a string read back
# keeps its NUL bytes.
# added 2026-12-17 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the JSON written to the output file, and the error message that
# rs.set() raised for each bad table.
. ${srcdir:=.}/diag.sh init

luadir="$PWD/$RSYSLOG_DYNNAME.luadir"
rm -rf "$luadir"
mkdir -p "$luadir"
cat > "$luadir/convert.lua" <<'LUAEOF'
local function fails(name, value)
    local ok, err = pcall(rs.set, "$!bad", value)
    rs.set("$!err!" .. name, not ok and err)
end
return function()
    local dense = {}
    for i = 1, 10000 do dense[i] = i end
    rs.set("$!dense", dense)
    local back = rs.get("$!dense")
    rs.set("$!dense", #back .. "," .. back[1] .. "," .. back[10000])
    rs.set("$!holes", { 1, nil, 3 })
    rs.set("$!small", { [5] = "e" })
    local nulls = { 11, 22 }
    for i = 3, 15 do nulls[i] = rs.null end
    rs.set("$!nulls", nulls)
    rs.set("$!obj", { a = { b = "c" } })
    rs.set("$!empty", {})
    rs.set("$!forced", setmetatable({}, { __is_array = true }))
    rs.set("$!forced_back", rs.get("$!forced"))
    rs.set("$!nested", { a = rs.get("$!forced") })
    rs.set("$!nested_back", rs.get("$!nested"))
    rs.set("$!nul", "a\0b")
    rs.set("$!nul_len", #rs.get("$!nul"))
    fails("sparse", { [200] = 5, [404] = 1 })
    fails("mixed", { a = 1, [5] = 2 })
    fails("zero", { [0] = 1 })
    fails("float", { [1.5] = 1 })
    fails("bool", { [true] = 1 })
    fails("func", { a = function() end })
end
LUAEOF

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")
template(name="outfmt" type="string" string="%$!%\n")

if ($msg contains "msgnum:") then {
    action(type="mmlua" luaPath="'$luadir'" luaFile="convert.lua")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 1 30
shutdown_when_empty
wait_shutdown

content_check '"dense": "10000,1,10000"'
content_check '"holes": [ 1, null, 3 ]'
content_check '"small": [ null, null, null, null, "e" ]'
content_check '"nulls": [ 11, 22, null, null, null, null, null, null, null, null, null, null, null, null, null ]'
content_check '"obj": { "a": { "b": "c" } }'
content_check '"empty": { }'
content_check '"forced": [ ]'
content_check '"forced_back": [ ]'
content_check '"nested_back": { "a": [ ] }'
content_check '"nul_len": 3'
content_check "\"sparse\": \"rs.set: '\$!bad': sparse array, largest index is 404 for only 2 elements\""
content_check "\"mixed\": \"rs.set: '\$!bad': key type is number, object keys must be strings\""
content_check "\"zero\": \"rs.set: '\$!bad': key type is number, object keys must be strings\""
content_check "\"float\": \"rs.set: '\$!bad': key type is number, object keys must be strings\""
content_check "\"bool\": \"rs.set: '\$!bad': key type is boolean, object keys must be strings\""
content_check "\"func\": \"rs.set: '\$!bad': value type is function, it cannot be converted\""
check_not_present '"bad"'
rm -rf "$luadir"
exit_test
