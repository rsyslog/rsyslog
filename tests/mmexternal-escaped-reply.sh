#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A short decoded message can arrive as a JSON reply larger than the
# configured line limit. Both messages must contain the complete decoded text.
. ${srcdir:=.}/diag.sh init

generate_conf
cat > "$RSYSLOG_DYNNAME.helper" <<'HELPER'
#!/bin/bash
while IFS= read -r line; do
    printf '{"msg":"'
    for ((i=0; i<115; i++)); do printf '%s' '\u0041'; done
    printf '"}\n'
done
HELPER
chmod +x "$RSYSLOG_DYNNAME.helper"
add_conf '
global(maxMessageSize="512")
module(load="../plugins/mmexternal/.libs/mmexternal")
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "msgnum:" then {
    action(type="mmexternal" binary="./'$RSYSLOG_DYNNAME'.helper '$RSYSLOG_DYNNAME'.side")
    action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
'
startup
injectmsg 0 2
wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
[ "$(grep -Ec '^A{115}$' "$RSYSLOG_OUT_LOG")" = 2 ] || error_exit 1
exit_test
