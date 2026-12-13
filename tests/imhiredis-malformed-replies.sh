#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: imhiredis must check the type of replies and reply
# elements before using them as strings (enclave.ai m9RLKT, kDjIWn, and the
# AUTH variant found in review).
#
# A Redis server, or anyone who can alter a plain-text connection to it,
# controls every reply. A small fake server (Python, RESP) is used:
# - phase "auth": a password is configured and AUTH is answered with an
#   integer (":1"). redisAuthentSynchronous() passed its NULL str to
#   strncmp(). The module must report an authentication failure and retry.
# - phase "role": ROLE is answered with an array whose first element is an
#   integer. redisGetServersList() passed its NULL str to strncmp().
# - phase "stream": ROLE says master; the first XREAD returns two entries.
#   The first entry's field name is an integer (":42"); _redisParseArrayReply()
#   passed a NULL key to json-c. The second entry is well formed; its field
#   "key" ends up in $!key.
# Oracle: rsyslogd survives all phases and shuts down normally (a crash
# makes the imdiag shutdown fail), the fake server saw the commands it was
# meant to answer, and in phase "stream" the well-formed entry is logged. In
# phase "auth" the server must see AUTH twice (the retry after the failure
# proves the input thread is still alive); the failure must be logged.
# The fake server is killed on every exit path (EXIT trap), so a failing run
# leaves no listener behind.
. ${srcdir:=.}/diag.sh init
require_plugin imhiredis ../contrib/imhiredis

start_fake_redis() {
	rm -f "$RSYSLOG_DYNNAME.redis.port" "$RSYSLOG_DYNNAME.redis.cmds"
	$PYTHON - "$1" "$RSYSLOG_DYNNAME.redis.port" "$RSYSLOG_DYNNAME.redis.cmds" <<'PY' &
import os, socket, sys, threading, time
mode, portfile, cmdfile = sys.argv[1:4]
srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", 0))
srv.listen(8)
xread_done = [False]

def bulk(s):
    return b"$%d\r\n%s\r\n" % (len(s), s)

def read_cmd(f):
    line = f.readline()
    if not line:
        return None
    if not line.startswith(b"*"):
        return line.strip().split()
    args = []
    for _ in range(int(line[1:])):
        n = int(f.readline()[1:])
        args.append(f.read(n + 2)[:-2])
    return args

def serve(conn):
    f = conn.makefile("rb")
    while True:
        cmd = read_cmd(f)
        if cmd is None:
            return
        name = cmd[0].upper() if cmd else b""
        with open(cmdfile, "ab") as log:
            log.write(name + b"\n")
        if name == b"AUTH":
            conn.sendall(b":1\r\n" if mode == "auth" else b"+OK\r\n")
        elif name == b"ROLE":
            if mode == "role":
                conn.sendall(b"*5\r\n:1\r\n" + bulk(b"localhost") + b":6379\r\n" + bulk(b"xxxx") + bulk(b"xxxx"))
            else:
                conn.sendall(b"*3\r\n" + bulk(b"master") + b":0\r\n*0\r\n")
        elif name == b"XREAD":
            if not xread_done[0]:
                xread_done[0] = True
                bad = b"*2\r\n" + bulk(b"1-0") + b"*2\r\n:42\r\n" + bulk(b"value")
                good = b"*2\r\n" + bulk(b"2-0") + b"*2\r\n" + bulk(b"key") + bulk(b"goodvalue")
                conn.sendall(b"*1\r\n*2\r\n" + bulk(b"mystream") + b"*2\r\n" + bad + good)
            else:
                time.sleep(0.2)
                conn.sendall(b"*-1\r\n")
        else:
            conn.sendall(b"+OK\r\n")

with open(portfile + ".tmp", "w") as p:
    p.write(str(srv.getsockname()[1]))
os.rename(portfile + ".tmp", portfile)
srv.settimeout(1)
deadline = time.time() + 300
while time.time() < deadline:
    try:
        c, _ = srv.accept()
    except socket.timeout:
        continue
    threading.Thread(target=serve, args=(c,), daemon=True).start()
PY
	fake_pid=$!
	trap 'kill $fake_pid 2>/dev/null' EXIT
	for i in $(seq 1 100); do
		[ -s "$RSYSLOG_DYNNAME.redis.port" ] && break
		$TESTTOOL_DIR/msleep 100
	done
	fake_port=$(cat "$RSYSLOG_DYNNAME.redis.port")
}

# wait_fake_cmd CMD [COUNT]: wait until the fake server saw CMD COUNT times
wait_fake_cmd() {
	for i in $(seq 1 300); do
		[ "$(grep -c "^$1\$" "$RSYSLOG_DYNNAME.redis.cmds" 2>/dev/null)" -ge "${2:-1}" ] && return 0
		$TESTTOOL_DIR/msleep 100
	done
	echo "FAIL: fake redis did not receive $1 ${2:-1} time(s)"
	error_exit 1
}

# phase "auth"
start_fake_redis auth
generate_conf
add_conf '
module(load="../contrib/imhiredis/.libs/imhiredis")
input(type="imhiredis" server="127.0.0.1" port="'$fake_port'" key="mykey" mode="queue" password="secret")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_fake_cmd AUTH 2
shutdown_when_empty
wait_shutdown
kill $fake_pid
wait $fake_pid 2>/dev/null
content_check "Authentication failure" "$RSYSLOG_OUT_LOG"

# phase "role"
rm -f "$RSYSLOG_OUT_LOG"
start_fake_redis role
generate_conf
add_conf '
module(load="../contrib/imhiredis/.libs/imhiredis")
input(type="imhiredis" server="127.0.0.1" port="'$fake_port'" key="mykey" mode="queue")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_fake_cmd ROLE
$TESTTOOL_DIR/msleep 1000
shutdown_when_empty
wait_shutdown
kill $fake_pid
wait $fake_pid 2>/dev/null

# phase "stream"
start_fake_redis stream
generate_conf 2
add_conf '
module(load="../contrib/imhiredis/.libs/imhiredis")
template(name="outfmt" type="string" string="%$!key%\n")
input(type="imhiredis" server="127.0.0.1" port="'$fake_port'" key="mystream" mode="stream")
action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt")
' 2
startup 2
wait_fake_cmd XREAD
wait_content "goodvalue" "$RSYSLOG2_OUT_LOG"
shutdown_when_empty 2
wait_shutdown 2
kill $fake_pid
wait $fake_pid 2>/dev/null
exit_test
