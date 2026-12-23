#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The maxFields action parameter bounds the number of distinct extension
# fields per record. With maxFields="2" a record with two fields must parse
# (OK) and a record with three distinct fields must fail (FAIL) without
# partial fields. maxFields="0" disables the limit, so a record with 300
# fields must parse. The first record over the limit must emit a single
# warning. Messages are injected through imdiag and the oracle is the exact
# output file after shutdown, so no timing assumption is involved.
# The YAML wrapper (yaml-mmleefparse-maxfields.sh) runs the same actions
# through the YAML frontend.
. ${srcdir:=.}/diag.sh init
require_plugin mmleefparse

generate_conf
if [ "${MMLEEF_MAXFIELDS_YAML:-}" = YES ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<'YAML_EOF'
version: 2
modules:
  - load: ../plugins/mmleefparse/.libs/mmleefparse
templates:
  - name: outfmt
    type: string
    string: "%programname% %parsesuccess% %$!leef!fields!k1%|%$!leef!fields!k3%\n"
rulesets:
  - name: leefparse
    statements:
      - if: '$programname == "limited"'
        then:
          - type: mmleefparse
            container: "!leef"
            delimiter: '|'
            maxFields: 2
          - type: omfile
            file: "@OUTPUT@"
            template: outfmt
      - if: '$programname == "unlimited"'
        then:
          - type: mmleefparse
            container: "!leef"
            delimiter: '|'
            maxFields: 0
          - type: omfile
            file: "@OUTPUT@"
            template: outfmt
YAML_EOF
	sed "s|@OUTPUT@|$RSYSLOG_OUT_LOG|g" "${RSYSLOG_DYNNAME}.yaml" > "${RSYSLOG_DYNNAME}.yaml.tmp" ||
		error_exit 1 "cannot substitute YAML output path"
	mv "${RSYSLOG_DYNNAME}.yaml.tmp" "${RSYSLOG_DYNNAME}.yaml" ||
		error_exit 1 "cannot install YAML configuration"
	add_conf 'include(file="'${RSYSLOG_DYNNAME}'.yaml")
call leefparse'
else
	add_conf '
module(load="../plugins/mmleefparse/.libs/mmleefparse")
template(name="outfmt" type="string" string="%programname% %parsesuccess% %$!leef!fields!k1%|%$!leef!fields!k3%\n")
if $programname == "limited" then {
    action(type="mmleefparse" container="!leef" delimiter="|" maxFields="2")
    action(type="omfile" file="'${RSYSLOG_OUT_LOG}'" template="outfmt")
}
if $programname == "unlimited" then {
    action(type="mmleefparse" container="!leef" delimiter="|" maxFields="0")
    action(type="omfile" file="'${RSYSLOG_OUT_LOG}'" template="outfmt")
}'
fi
add_conf '
if $msg contains "extension fields (maxFields)" then
    action(type="omfile" file="'${RSYSLOG_DYNNAME}'.warnings")
'
startup
hdr='LEEF:1.0|vendor|product|1|event|'
injectmsg_literal "<14>Sep 17 13:45:35 host limited: ${hdr}k1=a|k2=b"
injectmsg_literal "<14>Sep 17 13:45:35 host limited: ${hdr}k1=a|k2=b|k3=c"
injectmsg_literal "<14>Sep 17 13:45:35 host limited: ${hdr}k1=a|k2=b|k3=c|k4=d"
many=$(printf 'k%s=v|' $(seq 1 300))
injectmsg_literal "<14>Sep 17 13:45:35 host unlimited: ${hdr}${many}end=x"
shutdown_when_empty
wait_shutdown
export EXPECTED='limited OK a|
limited FAIL |
limited FAIL |
unlimited OK v|v'
cmp_exact
content_count_check "extension fields (maxFields)" 1 "${RSYSLOG_DYNNAME}.warnings"
exit_test
