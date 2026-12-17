#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# YAML companion of the rscript_mmlua_* tests: an mmlua action set through
# the YAML frontend, with every action parameter. luaFile is found in the
# second luaPath directory and requires a module from the first one;
# luaCPath ";;" gives Lua's default package.cpath; luaSafeEnv="off"
# leaves io available; errorFile receives the Lua error and, with
# luaRsDebug="on", the rs.debug() line; with reloadOnHUP="off", a HUP
# keeps the module read at config load.
# Oracle: the values the function set for each message, written to the
# output file, and the lines of the errorfile.
. ${srcdir:=.}/diag.sh init

luadir="$PWD/$RSYSLOG_DYNNAME.luadir"
errorfile="$PWD/$RSYSLOG_DYNNAME.errorfile"
mkdir -p "$luadir/first" "$luadir/second"
echo 'return { v = "first" }' > "$luadir/first/mod.lua"
cat > "$luadir/second/params.lua" <<'LUAEOF'
local mod = require("mod")
return function()
    rs.set("$!mod", mod.v)
    rs.set("$!cpath", package.cpath:find("?.so", 1, true) ~= nil)
    rs.set("$!io", io ~= nil)
    rs.debug("dbg from yaml")
    error("boom from yaml")
end
LUAEOF

generate_conf
add_conf '
template(name="outfmt" type="string" string="%$!%|%parsesuccess%\n")
include(file="'$RSYSLOG_DYNNAME'.yaml")
if ($msg contains "msgnum:") then {
    call main
}
'
cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../contrib/mmlua/.libs/mmlua"

rulesets:
  - name: main
    actions:
      - type: mmlua
        luaPath: ["$luadir/first", "$luadir/second"]
        luaCPath: ";;"
        luaFile: "params.lua"
        luaSafeEnv: "off"
        errorFile: "$errorfile"
        luaRsDebug: "on"
        reloadOnHUP: "off"
      - type: omfile
        file: "$RSYSLOG_OUT_LOG"
        template: outfmt
YAMLEOF
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 1
echo 'return { v = "changed" }' > "$luadir/first/mod.lua"
issue_HUP
injectmsg 1 1
wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown

content_check_with_count '{ "mod": "first", "cpath": true, "io": true }|FAIL' 2
content_check "mmlua: dbg from yaml" "$errorfile"
content_check "mmlua: error running 'params.lua': " "$errorfile"
content_check "boom from yaml" "$errorfile"
rm -rf "$luadir"
exit_test
