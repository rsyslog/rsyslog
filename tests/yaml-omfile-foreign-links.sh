#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# YAML companion of omfile-foreign-links.sh: when rsyslogd runs as root, an
# omfile action configured in YAML with followSymlinks "off" does not follow a
# directory link that belongs to another user, but follows one of root. With "on"
# and by default, links of other users are followed.
# Success means: the directory behind the first link stays empty, and the other
# three received the message. Needs root to give links to another user.
. ${srcdir:=.}/diag.sh init
if [ "$(id -u)" != "0" ]; then
	echo "test requires root"
	skip_test
fi
D="$PWD/$RSYSLOG_DYNNAME"
for name in foreign on default own; do
	mkdir "$D.$name.target"
	ln -s "$D.$name.target" "$D.$name.link"
done
chown_link 65534 "$D.foreign.link" "$D.on.link" "$D.default.link" || skip_test

cat >"${RSYSLOG_DYNNAME}.links.yaml" <<YAML_EOF
version: 2
templates:
  - name: outfmt
    type: string
    string: "%msg%\\n"
rulesets:
  - name: main
    statements:
      - if: '\$msg contains "link-test"'
        then:
          - type: omfile
            file: "$D.foreign.link/out.log"
            template: outfmt
            followSymlinks: "off"
          - type: omfile
            file: "$D.on.link/out.log"
            template: outfmt
            followSymlinks: "on"
          - type: omfile
            file: "$D.default.link/out.log"
            template: outfmt
          - type: omfile
            file: "$D.own.link/out.log"
            template: outfmt
            followSymlinks: "off"
YAML_EOF
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.links.yaml")
if $msg contains "link-test" then call main
'
startup
injectmsg_literal '<167>Mar  1 01:00:00 host tag: link-test'
shutdown_when_empty
wait_shutdown
if [ -n "$(ls -A "$D.foreign.target")" ]; then
	echo "FAIL: link of another user was followed"
	error_exit 1
fi
for name in on default own; do
	content_check "link-test" "$D.$name.target/out.log"
done
rm -rf "$D".*.target "$D".*.link
exit_test
