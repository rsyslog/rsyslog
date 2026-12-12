#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML twin of template-property-chained-transformations.sh: the same list
# template, with several property replacer options chained on one
# property, is defined in YAML instead of RainerScript. This checks that
# the YAML frontend passes the combined options through and that
# MsgGetProp's in-place post-processing paths give the same result.
# Oracle: one injected message renders six lines that must match the
# expected text exactly; values are fixed local variables, no timing.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")

local4.* {
	set $!control = "a\nb\tc";
	set $!pathlf = "x/y/z\n";
	set $!dotpath = "a/..";
	set $!regexcc = "a/b\tc";
	set $!word = "alphabet";
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: list
    elements:
      - constant: {value: "upper_space="}
      - property: {name: "$!control", caseconversion: upper, controlcharacters: space}
      - constant: {value: "\nlower_drop="}
      - property: {name: "$!control", caseconversion: lower, controlcharacters: drop}
      - constant: {value: "\nsubstr_sec_lf="}
      - property: {name: "$!pathlf", position.from: "2", position.to: "99", securepath: replace, droplastlf: "on"}
      - constant: {value: "\nsubstr_dotdot="}
      - property: {name: "$!dotpath", position.from: "2", position.to: "4", securepath: drop}
      - constant: {value: "\nregex_escape="}
      - property: {name: "$!regexcc", regex.expression: "b.*", regex.type: ERE, controlcharacters: escape-octal, securepath: drop}
      - constant: {value: "\nnothing_to_do="}
      - property: {name: "$!word", controlcharacters: drop, securepath: replace, droplastlf: "on"}
      - constant: {value: "\n"}
YAMLEOF

startup
injectmsg_literal '<167>1 2003-08-24T05:14:15.000003-07:00 host app proc msgid - trigger'
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 6
shutdown_when_empty
wait_shutdown

export EXPECTED='upper_space=A B C
lower_drop=abc
substr_sec_lf=_y_z
substr_dotdot=_.
regex_escape=b#011c
nothing_to_do=alphabet'
cmp_exact
exit_test
