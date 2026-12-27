#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that the Prometheus HELP text is valid UTF-8 even if a statistics
# name is not. Message data is used as dynstats counter name, once with a
# valid multi-byte character and once with the byte 0xff. The emitted stats
# file is the oracle: the HELP line must show the valid name unchanged and
# U+FFFD in place of the invalid byte, and the raw byte must not be present.
# STATS_PROM_UTF8_YAML=1 loads impstats through the YAML frontend (used by
# yaml-stats-prometheus-help-utf8.sh).

. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
ruleset(name="stats") {
  action(type="omfile" file="'${RSYSLOG_DYNNAME}'.out.stats.log")
}

dyn_stats(name="msg_stats")

set $.msg_prefix = field($msg, 32, 1);
set $.increment_successful = dyn_inc("msg_stats", $.msg_prefix);

action(type="omfile" file="'${RSYSLOG_OUT_LOG}'")
'
if [ "${STATS_PROM_UTF8_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/impstats/.libs/impstats"
    interval: "1"
    severity: "7"
    ruleset: stats
    bracketing: "on"
    format: prometheus
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../plugins/impstats/.libs/impstats" interval="1" severity="7" ruleset="stats" bracketing="on"
	format="prometheus")
'
fi

startup
injectmsg_literal $'<167>Mar  6 16:57:54 172.20.245.8 %PIX-7-710005:gr\xc3\xbcn 001'
injectmsg_literal $'<167>Mar  6 16:57:54 172.20.245.8 %PIX-7-710005:bad\xff 002'
wait_queueempty
wait_content 'U__msg__stats__bad_xFF___total' "${RSYSLOG_DYNNAME}.out.stats.log"
shutdown_when_empty
wait_shutdown

custom_content_check $'# HELP U__msg__stats__gr_FC_n__total rsyslog stats: origin="dynstats.bucket" object="msg_stats", counter="gr\xc3\xbcn"' \
    "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check $'# HELP U__msg__stats__bad_xFF___total rsyslog stats: origin="dynstats.bucket" object="msg_stats", counter="bad\xef\xbf\xbd"' \
    "${RSYSLOG_DYNNAME}.out.stats.log"
custom_assert_content_missing $'\xff' "${RSYSLOG_DYNNAME}.out.stats.log"
exit_test
