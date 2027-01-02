#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check that a message-derived dynafile name cannot take the name of the
# ".encinfo" state file which the crypto provider keeps next to another
# dynafile. With one encrypted file per HOSTNAME, a message from host
# "victim.encinfo" is sent first, then one from host "victim".
#
# Pass: the first message is discarded (no log file "victim.encinfo" was
# opened, so its own state file "victim.encinfo.encinfo" does not exist), the
# log of "victim" has data and "victim.encinfo" is a regular state file
# (starts with "FILETYPE:").
# Fail: without the check omfile writes the first message to "victim.encinfo";
# the provider then rejects that file as state file of "victim" and the log of
# "victim" stays empty.
# yaml-omfile-dynafile-cry-statefile.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp

export CRY_ROOT="${RSYSLOG_DYNNAME}.logs"
rm -rf "$CRY_ROOT"
mkdir -p "$CRY_ROOT"

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
templates:
  - name: dynfile
    type: string
    string: "$CRY_ROOT/%HOSTNAME:::secpath-replace%"
  - name: outfmt
    type: string
    string: "%msg%\\n"

rulesets:
  - name: rs
    actions:
      - type: omfile
        dynafile: dynfile
        template: outfmt
        cry.provider: gcry
        cry.keyfile: "$RSYSLOG_DYNNAME.keyfile"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
template(name="dynfile" type="string" string="'$CRY_ROOT'/%HOSTNAME:::secpath-replace%")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="rs") {
	action(type="omfile" dynafile="dynfile" template="outfmt"
	       cry.provider="gcry" cry.keyfile="'$RSYSLOG_DYNNAME.keyfile'")
}
'
fi
add_conf '
$rulesetparser rsyslog.rfc5424
local4.debug call rs
'
printf "1234567890123456" > $RSYSLOG_DYNNAME.keyfile

startup
{
	printf '<167>1 2003-03-01T01:00:00.000Z victim.encinfo app - - - state-file-name\n'
	printf '<167>1 2003-03-01T01:00:00.000Z victim app - - - valid-record\n'
} > "${RSYSLOG_DYNNAME}.input"
tcpflood -B -I "${RSYSLOG_DYNNAME}.input"
shutdown_when_empty
wait_shutdown

if [ -e "${CRY_ROOT}/victim.encinfo.encinfo" ]; then
	echo "FAIL: dynafile was created under the name of a crypto provider state file"
	ls -l "$CRY_ROOT"
	rm -rf "$CRY_ROOT"
	error_exit 1
fi
if [ ! -s "${CRY_ROOT}/victim" ]; then
	echo "FAIL: encrypted dynafile of host 'victim' was not written"
	ls -l "$CRY_ROOT"
	rm -rf "$CRY_ROOT"
	error_exit 1
fi
if [ "$(head -c 9 "${CRY_ROOT}/victim.encinfo")" != "FILETYPE:" ]; then
	echo "FAIL: ${CRY_ROOT}/victim.encinfo is not a crypto provider state file"
	ls -l "$CRY_ROOT"
	rm -rf "$CRY_ROOT"
	error_exit 1
fi

rm -rf "$CRY_ROOT"
exit_test
