#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A one-entry cache forces a close with pending asynchronous writes.
# After shutdown each gzip file must have a valid trailer and contain
# exactly the record that selected its name, including the final file.
# yaml-gzipwr-evict.sh runs the same with the YAML frontend.
. "${srcdir:=.}/diag.sh" init
check_command_available python3
generate_conf
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
templates:
  - name: out
    type: string
    string: "%msg:F,58:2%\\n"
  - name: path
    type: string
    string: "$RSYSLOG_DYNNAME.%msg:F,58:2%.gz"

rulesets:
  - name: rs
    actions:
      - type: omfile
        dynaFile: path
        dynaFileCacheSize: "1"
        template: out
        zipLevel: "6"
        veryRobustZip: "off"
        asyncWriting: "on"
        flushOnTXEnd: "off"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
template(name="out" type="string" string="%msg:F,58:2%\n")
template(name="path" type="string" string="'$RSYSLOG_DYNNAME'.%msg:F,58:2%.gz")
ruleset(name="rs") {
    action(type="omfile" dynaFile="path" dynaFileCacheSize="1"
        template="out" zipLevel="6" veryRobustZip="off"
        asyncWriting="on" flushOnTXEnd="off")
}
'
fi
add_conf '
local4.* call rs
'
startup
injectmsg 0 12
shutdown_when_empty
wait_shutdown
python3 - "$RSYSLOG_DYNNAME" <<'PY' || error_exit 1
import gzip
import sys
for i in range(12):
    key = f"{i:08d}"
    with gzip.open(f"{sys.argv[1]}.{key}.gz", "rt") as f:
        assert f.read() == key + "\n"
PY
exit_test
