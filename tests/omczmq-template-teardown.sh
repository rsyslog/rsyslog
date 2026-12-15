#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# omczmq hands the action's template request its own copy of the configured
# template name. Before, an action with an explicit template= passed the
# instance's string, which was then freed by both owners at shutdown.
# Stimulus: one omczmq action with template= (and one with dynatopic, whose
# topic templates follow the same ownership rule) is loaded, gets a message
# and is torn down. Oracle: rsyslogd exits cleanly; a double free aborts in a
# normal glibc build and is reported by ASan in the sanitizer lanes.
# With OMCZMQ_TEMPLATE_YAML=1 (yaml-omczmq-template-teardown.sh) the actions
# are configured through the YAML frontend instead. abortOnUncleanConfig makes
# a rejected omczmq action fail the test instead of being skipped silently.
. ${srcdir:=.}/diag.sh init
[ -f ../contrib/omczmq/.libs/omczmq.so ] || skip_test "omczmq not built"
generate_conf
if [ "${OMCZMQ_TEMPLATE_YAML:-0}" = "1" ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
modules:
  - load: "../contrib/omczmq/.libs/omczmq"

templates:
  - name: czmqfmt
    type: string
    string: "%msg%"
  - name: czmqtopic
    type: string
    string: "topic"

rulesets:
  - name: czmq
    actions:
      - type: omczmq
        socktype: "PUB"
        endpoints: "inproc://template-teardown"
        template: czmqfmt
        sendtimeout: "100"
      - type: omczmq
        socktype: "PUB"
        endpoints: "inproc://template-teardown-topic"
        template: czmqfmt
        topics: "czmqtopic"
        dynatopic: "on"
        sendtimeout: "100"
YAMLEOF
	add_conf '
global(abortOnUncleanConfig="on")
include(file="'${RSYSLOG_DYNNAME}'.yaml")
if $msg contains "msgnum:" then call czmq
'
else
	add_conf '
global(abortOnUncleanConfig="on")
module(load="../contrib/omczmq/.libs/omczmq")
template(name="czmqfmt" type="string" string="%msg%")
template(name="czmqtopic" type="string" string="topic")
if $msg contains "msgnum:" then {
	action(type="omczmq" socktype="PUB" endpoints="inproc://template-teardown"
	       template="czmqfmt" sendtimeout="100")
	action(type="omczmq" socktype="PUB" endpoints="inproc://template-teardown-topic"
	       template="czmqfmt" topics="czmqtopic" dynatopic="on" sendtimeout="100")
}
'
fi
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
exit_test
