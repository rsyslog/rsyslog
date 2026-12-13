#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A helper closes its reply pipe first. Two completion markers prove that
# both instances saw EOF on stdin and the queue resumed after each exit.
# MMEXTERNAL_REPLY_EOF_YAML=1 configures mmexternal and omfile through the
# YAML frontend (used by yaml-mmexternal-reply-eof.sh).
. ${srcdir:=.}/diag.sh init

generate_conf
cat > "$RSYSLOG_DYNNAME.helper" <<'HELPER'
#!/bin/bash
IFS= read -r line || exit 1
exec 1>&- 2>&-
while IFS= read -r line; do :; done
echo done >> "$1"
HELPER
chmod +x "$RSYSLOG_DYNNAME.helper"
if [ "${MMEXTERNAL_REPLY_EOF_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/mmexternal/.libs/mmexternal"
templates:
  - name: outfmt
    type: string
    string: "%msg%\\n"
rulesets:
  - name: mmext
    actions:
      - type: mmexternal
        binary: "./$RSYSLOG_DYNNAME.helper $RSYSLOG_DYNNAME.side"
      - type: omfile
        template: outfmt
        file: "$RSYSLOG_OUT_LOG"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call mmext
'
else
	add_conf '

module(load="../plugins/mmexternal/.libs/mmexternal")
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "msgnum:" then {
    action(type="mmexternal" binary="./'$RSYSLOG_DYNNAME'.helper '$RSYSLOG_DYNNAME'.side")
    action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
	'
fi
startup
injectmsg 0 2
wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
content_check_with_count 'msgnum:' 2
[ "$(grep -c '^done$' "$RSYSLOG_DYNNAME.side")" = 2 ] || error_exit 1
exit_test
