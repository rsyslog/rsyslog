#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check the omfwd parameter rebindOnHup. A helper offers two TCP listeners and
# one UDP socket and records "<listener> <connection number> <message>" for
# each message, so a new TCP connection is visible as a new number.
# Three actions get the same messages: TCP with rebindOnHup="on", TCP without
# the parameter, and UDP with rebindOnHup="on". One message is sent before a
# HUP and one after it. The first message must have arrived everywhere before
# the HUP, so both TCP actions are known to have a connection at that time.
# issue_HUP returns when the HUP was processed, so no timing is involved.
# Oracle: the second message uses connection 2 where the parameter is on and
# still connection 1 where it is not set (the default must not change). UDP
# has no connections; there the message must arrive and rsyslog must log the
# rebind, exactly once per HUP. The UDP source port is not compared, as the
# system may assign the same one again.
# With OMFWD_REBIND_YAML=1 (yaml-omfwd-rebind-on-hup.sh) the three actions are
# configured through the YAML frontend instead.
. ${srcdir:=.}/diag.sh init
if [ "${OMFWD_REBIND_YAML:-0}" = "1" ]; then
	require_yaml_support
fi
ports="$RSYSLOG_DYNNAME.ports"
record="$RSYSLOG_DYNNAME.record"
touch "$record"
$PYTHON - "$ports" "$record" <<'PY' &
import os
import socket
import sys
import threading

ports, record = sys.argv[1], sys.argv[2]
lock = threading.Lock()


def note(name, conn, data):
    with lock:
        with open(record, "a") as f:
            f.write("%s %d %s\n" % (name, conn, data.decode().strip()))


def read_conn(name, nbr, conn):
    for line in conn.makefile("rb"):
        note(name, nbr, line)


def serve_tcp(name, srv):
    nbr = 0
    while True:
        conn, _ = srv.accept()
        nbr += 1
        threading.Thread(target=read_conn, args=(name, nbr, conn), daemon=True).start()


srvs = []
for name in ("on", "off"):
    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen(5)
    srvs.append(srv)
    threading.Thread(target=serve_tcp, args=(name, srv), daemon=True).start()
udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
udp.bind(("127.0.0.1", 0))
srvs.append(udp)
with open(ports + ".tmp", "w") as f:
    f.write(" ".join(str(s.getsockname()[1]) for s in srvs) + "\n")
os.rename(ports + ".tmp", ports)
while True:
    note("udp", 0, udp.recvfrom(65535)[0])
PY
helper_pid=$!
trap 'kill $helper_pid 2>/dev/null' EXIT
wait_file_exists "$ports"
read -r port_on port_off port_udp < "$ports"

generate_conf
if [ "${OMFWD_REBIND_YAML:-0}" = "1" ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
templates:
  - name: outfmt
    type: string
    string: "%msg:F,58:2%\n"

rulesets:
  - name: fwd
    actions:
      - type: omfwd
        template: outfmt
        target: 127.0.0.1
        port: "$port_on"
        protocol: tcp
        rebindonhup: "on"
      - type: omfwd
        template: outfmt
        target: 127.0.0.1
        port: "$port_off"
        protocol: tcp
      - type: omfwd
        template: outfmt
        target: 127.0.0.1
        port: "$port_udp"
        protocol: udp
        rebindonhup: "on"
YAMLEOF
	add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
else
	add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="fwd") {
	action(type="omfwd" template="outfmt" target="127.0.0.1" port="'$port_on'"
	       protocol="tcp" rebindOnHup="on")
	action(type="omfwd" template="outfmt" target="127.0.0.1" port="'$port_off'"
	       protocol="tcp")
	action(type="omfwd" template="outfmt" target="127.0.0.1" port="'$port_udp'"
	       protocol="udp" rebindOnHup="on")
}
'
fi
add_conf '
if $msg contains "msgnum:" then call fwd
syslog.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
injectmsg 0 1
wait_file_lines "$record" 3
issue_HUP
injectmsg 1 1
wait_file_lines "$record" 6
shutdown_when_empty
wait_shutdown

export EXPECTED="off 1 00000000
off 1 00000001
on 1 00000000
on 2 00000001
udp 0 00000000
udp 0 00000001"
sort "$record" > "$record.sorted"
cmp_exact "$record.sorted"
content_count_check "127.0.0.1:$port_on after HUP, reconnecting" 1
content_count_check "127.0.0.1:$port_udp after HUP, reconnecting" 1
check_not_present "127.0.0.1:$port_off after HUP, reconnecting"
exit_test
