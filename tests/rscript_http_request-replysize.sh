#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The fmhttp module parameter maxReplySize lowers the http_request() reply
# ceiling. With maxReplySize="512" a loopback echo reply of exactly 512 bytes
# must be returned unchanged, while one extra byte must return the numeric
# error value 0 and log a size diagnostic naming the 512-byte limit.
# maxMessageSize is set to 256 on purpose: the reply limit must not depend
# on it, so the 512-byte reply proves existing large-reply setups keep working.
# The oracle is the exact output file after shutdown plus the logged
# diagnostic; no timing assumption is involved.
# With FMHTTP_REPLYSIZE_YAML=YES (yaml-rscript_http_request-replysize.sh) the
# module and its parameter are loaded through the YAML frontend.
. ${srcdir:=.}/diag.sh init
omhttp_start_server 0 --interface 127.0.0.1 --echo-get
trap 'if [ -d "$omhttp_work_dir" ]; then omhttp_stop_server; fi' EXIT
generate_conf
payload=$(printf '%0512d' 0 | tr 0 a)
if [ "${FMHTTP_REPLYSIZE_YAML:-}" = YES ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<'YAML_EOF'
modules:
  - load: ../plugins/fmhttp/.libs/fmhttp
    maxReplySize: 512
YAML_EOF
	FMHTTP_LOAD='include(file="'${RSYSLOG_DYNNAME}'.yaml")'
else
	FMHTTP_LOAD='module(load="../plugins/fmhttp/.libs/fmhttp" maxReplySize="512")'
fi
add_conf '
global(maxMessageSize="256")
'"${FMHTTP_LOAD}"'
template(name="outfmt" type="string" string="%$.ok% %$.big%\n")
if $msg contains "msgnum:" then {
    set $.url = "http://127.0.0.1:'$omhttp_server_lstnport'/testbench/echo-get.php?content='$payload'";
    set $.ok = http_request($.url);
    set $.big = http_request($.url & "b");
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
EXPECTED="$payload 0" cmp_exact "$RSYSLOG_OUT_LOG"
content_check "reply exceeds 512 bytes" "$RSYSLOG_DYNNAME.started"
omhttp_stop_server
exit_test
