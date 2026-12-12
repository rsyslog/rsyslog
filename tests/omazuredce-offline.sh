#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A refused local proxy keeps token requests offline. Both the failed
# request and the following file action must be seen before shutdown.
. ${srcdir:=.}/diag.sh init
require_plugin omazuredce
export https_proxy=http://127.0.0.1:1 HTTPS_PROXY=http://127.0.0.1:1
export no_proxy= NO_PROXY=
generate_conf
add_conf '
module(load="../plugins/omazuredce/.libs/omazuredce")
if $msg contains "msgnum:" then {
    action(type="omazuredce" name="offline-azure" client_id="dummy" client_secret="dummy"
           tenant_id="dummy" dce_url="https://example.invalid" dcr_id="dummy"
           table_name="Custom_Test" action.resumeRetryCount="0" flush_timeout_ms="0")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
}
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
content_check "omazuredce: token request failed" "$RSYSLOG_DYNNAME.started"
content_check "msgnum:"
exit_test
