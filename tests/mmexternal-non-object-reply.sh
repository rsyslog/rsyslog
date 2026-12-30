#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: an mmexternal program that replies with valid JSON which is
# not an object (an array, a string) must have its reply rejected AND freed.
# MsgSetPropsViaJSON() used to return RS_RET_JSON_UNUSABLE without releasing
# the parsed value, so every such reply was leaked.
# Pass/fail: each rejected reply must be reported as "invalid reply" and all
# messages must reach the following action unmodified. The leak itself is
# detected by the memory checker: mmexternal-non-object-reply-vg.sh runs this
# test under valgrind, which fails on the lost json objects.
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
module(load="../plugins/mmexternal/.libs/mmexternal")
template(name="outfmt" type="string" string="msg=%msg%\n")
action(type="mmexternal" binary="'$srcdir'/testsuites/mmexternal-non-object-reply-bin.sh")
action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
injectmsg literal "<13>Mar 10 01:00:00 host tag:test-reply-array"
injectmsg literal "<13>Mar 10 01:00:00 host tag:test-reply-string"
injectmsg literal "<13>Mar 10 01:00:00 host tag:test-reply-object"
shutdown_when_empty
wait_shutdown

content_check "msg=test-reply-array"
content_check "msg=test-reply-string"
content_check "msg=test-reply-object"
content_count_check "mmexternal: invalid reply" 2
exit_test
