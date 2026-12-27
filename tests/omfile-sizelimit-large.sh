#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# intent: a rotation.sizeLimit of 2 GiB or more must be honored as configured.
#
# regression guard: omfile stored the parsed 64-bit size through an (int) cast,
# so only the low 32 bits were kept. "2g" became negative and every batch that
# found the file open ran the rotation command; "4194305k" (4 GiB + 1 KiB)
# became 1 KiB and the file was rotated once it held 1 KiB.
#
# oracle: both files stay far below their limit, so the rotation command must
# never run. It would leave a marker file, which must not exist, and each file
# must hold every message (seq_check). The two injectmsg calls are separated
# by wait_queueempty so that the second one is a batch of its own and finds
# the file already open.
#
# OMFILE_SIZELIMIT_YAML=1 configures the actions through the YAML frontend
# (used by yaml-omfile-sizelimit-large.sh).
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=2000
echo "echo \"\$1\" >> $RSYSLOG_DYNNAME.rotated
mv -f \"\$1\" \"\$1.prev\"
"   > $RSYSLOG_DYNNAME.rotate.sh
chmod +x $RSYSLOG_DYNNAME.rotate.sh
generate_conf
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
'
if [ "${OMFILE_SIZELIMIT_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
rulesets:
  - name: files
    actions:
      - type: omfile
        file: "$RSYSLOG_OUT_LOG"
        template: outfmt
        rotation.sizeLimit: "2g"
        rotation.sizeLimitCommand: "./$RSYSLOG_DYNNAME.rotate.sh"
      - type: omfile
        file: "$RSYSLOG2_OUT_LOG"
        template: outfmt
        rotation.sizeLimit: "4194305k"
        rotation.sizeLimitCommand: "./$RSYSLOG_DYNNAME.rotate.sh"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call files
'
else
	add_conf '
if $msg contains "msgnum:" then {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt"
		rotation.sizeLimit="2g"
		rotation.sizeLimitCommand="./'$RSYSLOG_DYNNAME.rotate.sh'")
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt"
		rotation.sizeLimit="4194305k"
		rotation.sizeLimitCommand="./'$RSYSLOG_DYNNAME.rotate.sh'")
}
'
fi
startup
injectmsg 0 1000
wait_queueempty
injectmsg 1000 1000
shutdown_when_empty
wait_shutdown
check_file_not_exists $RSYSLOG_DYNNAME.rotated
seq_check
export SEQ_CHECK_FILE=$RSYSLOG2_OUT_LOG
seq_check
exit_test
