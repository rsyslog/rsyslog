#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# Lookup keys in every form: IPv4, IPv6, IPv4-mapped IPv6, addresses
# missing from the database, and keys that are not looked up: a legacy
# IPv4 form (an integer), an IPv6 address with a zone id, invalid keys.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="string" string="%$!ip%|%$!iplocation%\n")

module(load="../plugins/mmdblookup/.libs/mmdblookup")
module(load="../plugins/mmnormalize/.libs/mmnormalize")
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="testing")

ruleset(name="testing") {
	action(type="mmnormalize" rulebase="'$srcdir'/mmdb.rb")
	action(type="mmdblookup" mmdbfile="'$srcdir'/GeoIP2-City-Test.mmdb" key="$!ip"
		fields=[":cc:!country!iso_code", "!city!names!en"])
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}'
startup
for ip in 81.2.69.160 2001:218::1 ::ffff:81.2.69.160 1359103392 10.0.0.1 \
		fe80::1%lo 081.2.69.160 notanip; do
	tcpflood -m 1 -j "$ip\ "
done
shutdown_when_empty
wait_shutdown

# one connection per message: the arrival order is not fixed
LC_ALL=C sort -o "$RSYSLOG_OUT_LOG" "$RSYSLOG_OUT_LOG"
export EXPECTED='081.2.69.160|
10.0.0.1|
1359103392|
2001:218::1|{ "cc": "JP" }
81.2.69.160|{ "cc": "GB", "city": { "names": { "en": "London" } } }
::ffff:81.2.69.160|{ "cc": "GB", "city": { "names": { "en": "London" } } }
fe80::1%lo|
notanip|'
cmp_exact
exit_test
