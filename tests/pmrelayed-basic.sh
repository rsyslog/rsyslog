#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# pmrelayed restores fromhost-ip, fromhost, fromhost-port and timegenerated
# from the JSON header of a relayed message, and the next parsers then parse
# the original message. The port may be a JSON integer or a decimal string,
# and the name may only hold the characters of a host name or of an address,
# up to 253 characters. An IPv6 address may end with a zone index.
# A null or empty address or name, and a null, empty or zero port, clear the
# value. A missing key keeps the value of the relay connection. Invalid values
# and unknown keys are ignored while the rest of the header still applies.
# A restored timegenerated is also where an RFC 3164 date takes its year and
# time zone, so timereported is printed in RFC 3339 form when it is restored.
# Oracle: exact output after synchronized shutdown. The connection port is
# written by tcpflood, and a reception time outside 2001 is printed as "now".
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
require_plugin pmrelayed ../contrib/pmrelayed
generate_conf
add_conf '
global(net.enableDNS="off")
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmrelayed/.libs/pmrelayed")
template(name="tg" type="string" string="%timegenerated:::date-rfc3339%")
template(name="tr" type="string" string="%timereported%")
template(name="tr3339" type="string" string="%timereported:::date-rfc3339%")
template(name="outfmt" type="string"
 string="%fromhost-ip%|%fromhost%|%fromhost-port%|%$.tg%|%$.tr%|%pri%|%hostname%|%syslogtag%|%msg%\n")
ruleset(name="relay" parser=["rsyslog.relayed", "rsyslog.rfc5424", "rsyslog.rfc3164"]) {
 set $.tg = exec_template("tg");
 if not ($.tg startswith "2001-") then set $.tg = "now";
 set $.tr = exec_template("tr");
 if $.tg != "now" then set $.tr = exec_template("tr3339");
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="relay")
'
cat > "$RSYSLOG_DYNNAME.input" <<'INPUT'
{"fromhost-ip":"192.0.2.1","fromhost":"host1.example.net","fromhost-port":514,"timegenerated":"2001-02-03T04:05:06.789012+01:00"}<165>1 2003-10-11T22:14:15.003Z host1 app 42 ID47 - rfc5424 message
{"fromhost-ip":"2001:db8::2","fromhost-port":"65535","timegenerated":"2001-02-03T04:05:06Z"}<13>Feb  5 01:02:03 host2 tag2: IPv6 address, port as string
{}<13>Feb  5 01:02:03 host3 tag3: empty header
{"fromhost-ip":"192.0.2.4","fromhost-port":65535,"unknown":[1,2],"/g":1,"x":"y"}<13>Feb  5 01:02:03 host4 tag4: unknown keys
{"fromhost-ip":null,"fromhost":null,"fromhost-port":null}<13>Feb  5 01:02:03 host5 tag5: null values clear
{"fromhost-ip":"","fromhost":"","fromhost-port":""}<13>Feb  5 01:02:03 host5 tag5: empty values clear
{"fromhost-ip":"192.0.2.51","fromhost-port":0}<13>Feb  5 01:02:03 host5 tag5: port 0 clears
{"fromhost-ip":"192.0.2.52","fromhost-port":"0"}<13>Feb  5 01:02:03 host5 tag5: port "0" clears
{"fromhost-ip":"300.1.1.1","fromhost-port":514}<13>Feb  5 01:02:03 host6 tag6: invalid address
{"fromhost-ip":1,"timegenerated":"2001-02-03T04:05:06Z"}<13>Feb  5 01:02:03 host6 tag6: address not a string
{"fromhost-ip":"192.0.2.6\u0000x"}<13>Feb  5 01:02:03 host6 tag6: address with a NUL
{"fromhost-ip":"\u0000"}<13>Feb  5 01:02:03 host6 tag6: address of a NUL
{"fromhost-ip":"192.0.2.71","fromhost-port":65536}<13>Feb  5 01:02:03 host7 tag7: port too big
{"fromhost-ip":"192.0.2.72","fromhost-port":-1}<13>Feb  5 01:02:03 host7 tag7: negative port
{"fromhost-ip":"192.0.2.73","fromhost-port":514.5}<13>Feb  5 01:02:03 host7 tag7: port not an integer
{"fromhost-ip":"192.0.2.74","fromhost-port":true}<13>Feb  5 01:02:03 host7 tag7: port as boolean
{"fromhost-ip":"192.0.2.75","fromhost-port":"65536"}<13>Feb  5 01:02:03 host7 tag7: port string too big
{"fromhost-ip":"192.0.2.76","fromhost-port":"0514"}<13>Feb  5 01:02:03 host7 tag7: port string with leading zero
{"fromhost-ip":"192.0.2.77","fromhost-port":"+514"}<13>Feb  5 01:02:03 host7 tag7: port string with sign
{"fromhost-ip":"192.0.2.78","fromhost-port":"51a"}<13>Feb  5 01:02:03 host7 tag7: port string not a number
{"fromhost-ip":"192.0.2.79","fromhost-port":"514\u0000x"}<13>Feb  5 01:02:03 host7 tag7: port string with a NUL
{"fromhost-ip":"192.0.2.81","timegenerated":"Feb  3 04:05:06"}<13>Feb  5 01:02:03 host8 tag8: RFC 3164 date
{"fromhost-ip":"192.0.2.82","timegenerated":"2001-13-03T04:05:06Z"}<13>Feb  5 01:02:03 host8 tag8: month 13
{"fromhost-ip":"192.0.2.83","timegenerated":981173106}<13>Feb  5 01:02:03 host8 tag8: date as number
{"fromhost-ip":"192.0.2.84","timegenerated":"2001-02-03T04:05:06Z x"}<13>Feb  5 01:02:03 host8 tag8: trailing text
{"fromhost-ip":"192.0.2.85","timegenerated":null}<13>Feb  5 01:02:03 host8 tag8: null date
{"fromhost-ip":"192.0.2.86","timegenerated":"2001-02-03T04:05:06Z\u0000x"}<13>Feb  5 01:02:03 host8 tag8: date with a NUL
{"fromhost":"host_9-a.Example.NET."}<13>Feb  5 01:02:03 host9 tag9: name with all accepted characters
{"fromhost":"2001:db8::9"}<13>Feb  5 01:02:03 host9 tag9: name as an IPv6 address
{"fromhost":"host 9"}<13>Feb  5 01:02:03 host9 tag9: name with a space
{"fromhost":"host\u00019"}<13>Feb  5 01:02:03 host9 tag9: name with a control character
{"fromhost":"host9\u0000x"}<13>Feb  5 01:02:03 host9 tag9: name with a NUL
{"fromhost":"h\u00f4te9"}<13>Feb  5 01:02:03 host9 tag9: name not ASCII
INPUT
# a name of 253 characters is the longest accepted, one more is ignored
NAME253=$(printf 'a%.0s' $(seq 253))
printf '{"fromhost":"%s"}<13>Feb  5 01:02:03 host9 tag9: name of 253 characters\n' "$NAME253" >> "$RSYSLOG_DYNNAME.input"
printf '{"fromhost":"%sa"}<13>Feb  5 01:02:03 host9 tag9: name too long\n' "$NAME253" >> "$RSYSLOG_DYNNAME.input"
cat >> "$RSYSLOG_DYNNAME.input" <<'INPUT'
{"fromhost":42}<13>Feb  5 01:02:03 host9 tag9: name not a string
{"fromhost-ip":"","fromhost":"host93"}<13>Feb  5 01:02:03 host9 tag9: address cleared, name set
{"fromhost-ip":"fe80::1%eth0","fromhost":"fe80::1%eth0"}<13>Feb  5 01:02:03 host10 tag10: address with a zone index
{"fromhost-ip":"fe80::1%"}<13>Feb  5 01:02:03 host10 tag10: empty zone index
{"fromhost-ip":"192.0.2.10%eth0"}<13>Feb  5 01:02:03 host10 tag10: zone index on an IPv4 address
{"fromhost-ip":"fe80::1%eth 0"}<13>Feb  5 01:02:03 host10 tag10: zone index with a space
{"fromhost-ip":"fe80::1%abcdefghijklmnop"}<13>Feb  5 01:02:03 host10 tag10: zone index too long
{"timegenerated":"2001-02-03T04:05:06+05:30"}<13>Feb  5 01:02:03 host11 tag11: RFC 3164 date in the year and zone of timegenerated
INPUT
startup
tcpflood -I "$RSYSLOG_DYNNAME.input" -w "$RSYSLOG_DYNNAME.conn_port"
assign_file_content CONN_PORT "$RSYSLOG_DYNNAME.conn_port"
wait_file_lines "$RSYSLOG_OUT_LOG" 43
shutdown_when_empty
wait_shutdown
export EXPECTED='192.0.2.1|host1.example.net|514|2001-02-03T04:05:06.789012+01:00|2003-10-11T22:14:15.003Z|165|host1|app[42]|rfc5424 message
2001:db8::2|127.0.0.1|65535|2001-02-03T04:05:06Z|2001-02-05T01:02:03Z|13|host2|tag2:| IPv6 address, port as string
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host3|tag3:| empty header
192.0.2.4|127.0.0.1|65535|now|Feb  5 01:02:03|13|host4|tag4:| unknown keys
|||now|Feb  5 01:02:03|13|host5|tag5:| null values clear
|||now|Feb  5 01:02:03|13|host5|tag5:| empty values clear
192.0.2.51|127.0.0.1||now|Feb  5 01:02:03|13|host5|tag5:| port 0 clears
192.0.2.52|127.0.0.1||now|Feb  5 01:02:03|13|host5|tag5:| port "0" clears
127.0.0.1|127.0.0.1|514|now|Feb  5 01:02:03|13|host6|tag6:| invalid address
127.0.0.1|127.0.0.1|conn|2001-02-03T04:05:06Z|2001-02-05T01:02:03Z|13|host6|tag6:| address not a string
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host6|tag6:| address with a NUL
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host6|tag6:| address of a NUL
192.0.2.71|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port too big
192.0.2.72|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| negative port
192.0.2.73|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port not an integer
192.0.2.74|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port as boolean
192.0.2.75|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port string too big
192.0.2.76|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port string with leading zero
192.0.2.77|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port string with sign
192.0.2.78|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port string not a number
192.0.2.79|127.0.0.1|conn|now|Feb  5 01:02:03|13|host7|tag7:| port string with a NUL
192.0.2.81|127.0.0.1|conn|now|Feb  5 01:02:03|13|host8|tag8:| RFC 3164 date
192.0.2.82|127.0.0.1|conn|now|Feb  5 01:02:03|13|host8|tag8:| month 13
192.0.2.83|127.0.0.1|conn|now|Feb  5 01:02:03|13|host8|tag8:| date as number
192.0.2.84|127.0.0.1|conn|now|Feb  5 01:02:03|13|host8|tag8:| trailing text
192.0.2.85|127.0.0.1|conn|now|Feb  5 01:02:03|13|host8|tag8:| null date
192.0.2.86|127.0.0.1|conn|now|Feb  5 01:02:03|13|host8|tag8:| date with a NUL
127.0.0.1|host_9-a.Example.NET.|conn|now|Feb  5 01:02:03|13|host9|tag9:| name with all accepted characters
127.0.0.1|2001:db8::9|conn|now|Feb  5 01:02:03|13|host9|tag9:| name as an IPv6 address
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host9|tag9:| name with a space
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host9|tag9:| name with a control character
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host9|tag9:| name with a NUL
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host9|tag9:| name not ASCII
127.0.0.1|'"$NAME253"'|conn|now|Feb  5 01:02:03|13|host9|tag9:| name of 253 characters
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host9|tag9:| name too long
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host9|tag9:| name not a string
|host93|conn|now|Feb  5 01:02:03|13|host9|tag9:| address cleared, name set
fe80::1%eth0|fe80::1%eth0|conn|now|Feb  5 01:02:03|13|host10|tag10:| address with a zone index
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host10|tag10:| empty zone index
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host10|tag10:| zone index on an IPv4 address
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host10|tag10:| zone index with a space
127.0.0.1|127.0.0.1|conn|now|Feb  5 01:02:03|13|host10|tag10:| zone index too long
127.0.0.1|127.0.0.1|conn|2001-02-03T04:05:06+05:30|2001-02-05T01:02:03+05:30|13|host11|tag11:| RFC 3164 date in the year and zone of timegenerated'
EXPECTED=${EXPECTED//|conn|/|$CONN_PORT|}
cmp_exact
exit_test
