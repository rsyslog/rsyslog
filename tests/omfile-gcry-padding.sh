#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A 20-byte record fills a 17-byte buffer and leaves three bytes. AES-CBC
# pads the two writes to 32 and 16 bytes. Check both writer paths after
# shutdown, including the plaintext if user tools are available. Memory
# checkers also verify that the padding fits the allocation.
# yaml-omfile-gcry-padding.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
printf '1234567890123456' > "$RSYSLOG_DYNNAME.key"
generate_conf
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
templates:
  - name: text
    type: string
    string: "1234567890123456789\\n"

rulesets:
  - name: rs
    actions:
      - type: omfile
        file: "$RSYSLOG_DYNNAME.sync"
        template: text
        ioBufferSize: "17"
        cry.provider: gcry
        cry.keyfile: "$RSYSLOG_DYNNAME.key"
      - type: omfile
        file: "$RSYSLOG_DYNNAME.async"
        template: text
        ioBufferSize: "17"
        asyncWriting: "on"
        cry.provider: gcry
        cry.keyfile: "$RSYSLOG_DYNNAME.key"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
template(name="text" type="string" string="1234567890123456789\n")
ruleset(name="rs") {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.sync" template="text"
           ioBufferSize="17" cry.provider="gcry" cry.keyfile="'$RSYSLOG_DYNNAME'.key")
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.async" template="text"
           ioBufferSize="17" asyncWriting="on" cry.provider="gcry" cry.keyfile="'$RSYSLOG_DYNNAME'.key")
}
'
fi
add_conf '
if $msg contains "msgnum:" then
    call rs
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
for suffix in sync async; do
    file="$RSYSLOG_DYNNAME.$suffix"
    [ "$(wc -c < "$file")" -eq 48 ] || error_exit 1
    if [ -x ../tools/rscryutil ]; then
        ../tools/rscryutil -l gcry -m CBC -K 1234567890123456 "$file" > "$file.plain" || error_exit 1
        printf '1234567890123456789\n' | cmp - "$file.plain" || error_exit 1
    fi
done
exit_test
