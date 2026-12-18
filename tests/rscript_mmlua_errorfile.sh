#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# mmlua errorfile: a lua runtime error is written to the errorfile, and a HUP
# reopens the file, so that a file moved away by logrotate is followed.
# rs.debug() writes to the errorfile only with luaRsDebug="on", and
# luaRsDebug="on" without errorfile is warned about at config load.
# Without errorfile, the first error is reported in the rsyslog log, then
# at most one report per minute and worker.
# added 2026-12-17 by Julien Thomas, with the help of Claude AI. Released under ASL 2.0
# Oracle: the lines in the errorfile before and after the HUP, in the
# rs.debug() file and in the rsyslog log, and the warning of rsyslogd -N1.
. ${srcdir:=.}/diag.sh init

luadir="$RSYSLOG_DYNNAME.luadir"
errorfile="$RSYSLOG_DYNNAME.errorfile"
rm -rf "$luadir"
mkdir -p "$luadir"
cat > "$luadir/boom.lua" <<'LUAEOF'
return function()
    error("boom " .. rs.get("$msg"):match("msgnum:(%d+)"))
end
LUAEOF
cat > "$luadir/dbg.lua" <<'LUAEOF'
return function()
    rs.debug("dbg " .. rs.get("$msg"):match("msgnum:(%d+)"))
end
LUAEOF

# luaRsDebug="on" without errorfile: a warning, not an error
cat > "$RSYSLOG_DYNNAME.nofile.conf" <<CONFEOF
module(load="../contrib/mmlua/.libs/mmlua")
action(type="mmlua" luaPath="$luadir" luaFile="dbg.lua" luaRsDebug="on")
CONFEOF
if ! ../tools/rsyslogd -C -N1 -M"$RSYSLOG_MODDIR" -f "$RSYSLOG_DYNNAME.nofile.conf" > "$RSYSLOG_DYNNAME.nofile.log" 2>&1; then
    echo "FAIL: luaRsDebug without errorfile should only warn"
    cat "$RSYSLOG_DYNNAME.nofile.log"
    error_exit 1
fi
content_check 'rs.debug() does nothing' "$RSYSLOG_DYNNAME.nofile.log"

generate_conf
add_conf '
module(load="../contrib/mmlua/.libs/mmlua")

if ($msg contains "msgnum:") then {
    action(type="mmlua" luaPath="'$luadir'" luaFile="boom.lua" errorFile="'$errorfile'")
    action(type="mmlua" luaPath="'$luadir'" luaFile="dbg.lua" errorFile="'$errorfile'.dbg"
           luaRsDebug="on")
    # luaRsDebug is off by default: rs.debug() does nothing
    action(type="mmlua" luaPath="'$luadir'" luaFile="dbg.lua" errorFile="'$errorfile'.nodbg")
    action(type="mmlua" luaPath="'$luadir'" luaFile="boom.lua")
}
if ($msg contains "Lua errors since") then {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.report")
}
'
startup
injectmsg 0 1
wait_file_lines "$errorfile" 1 30
mv "$errorfile" "$errorfile.rotated"
issue_HUP
injectmsg 1 1
wait_file_lines "$errorfile" 1 30
wait_file_lines "$RSYSLOG_DYNNAME.report" 1 30
shutdown_when_empty
wait_shutdown

if ! grep -q "mmlua: error running 'boom.lua': .*boom.lua:2: boom 00000000" "$errorfile.rotated"; then
    echo "FAIL: first error not in the rotated errorfile"
    cat "$errorfile.rotated"
    error_exit 1
fi
if ! grep -q "boom 00000001" "$errorfile" || grep -q "boom 00000000" "$errorfile"; then
    echo "FAIL: the errorfile was not reopened on HUP"
    cat "$errorfile"
    error_exit 1
fi
content_check "mmlua: dbg 00000000" "$errorfile.dbg"
content_check "mmlua: dbg 00000001" "$errorfile.dbg"
if [ -s "$errorfile.nodbg" ]; then
    echo "FAIL: rs.debug() wrote with luaRsDebug off"
    cat "$errorfile.nodbg"
    error_exit 1
fi
if ! grep -q "mmlua: 'boom.lua': Lua errors since the previous report: 1, latest: .*boom.lua:2: boom 00000000; set errorFile to log them all" "$RSYSLOG_DYNNAME.report"; then
    echo "FAIL: no report of the first error without errorfile"
    cat "$RSYSLOG_DYNNAME.report"
    error_exit 1
fi
check_not_present "boom 00000001" "$RSYSLOG_DYNNAME.report"
rm -rf "$luadir" "$errorfile" "$errorfile.rotated" "$errorfile.dbg" "$errorfile.nodbg"
exit_test
