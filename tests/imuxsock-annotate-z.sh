#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with Annotate="on" and useSpecialParser="off", a local sender must
# not be able to replace the trusted @[_PID=...] annotation by sending a
# zlib-compressed ('z' prefixed) datagram. The regular parser used to
# decompress the whole raw message; zlib stops at the end of the compressed
# stream, so the genuine annotation appended by imuxsock was discarded and a
# forged one from the compressed text took its place.
# Oracle: the sender (a Python helper) prints its own PID before sending a
# compressed record that carries a forged "_PID=1 _UID=0 _GID=0" block. The
# raw message logged after synchronized shutdown must carry the helper's real
# PID and must not contain the forged block.
. ${srcdir:=.}/diag.sh init
skip_platform "SunOS" "trusted property annotation depends on Linux credentials"
if ! grep -q '^#define HAVE_SCM_CREDENTIALS 1' ../config.h; then
	echo "imuxsock annotation requires SCM_CREDENTIALS"
	exit 77
fi
check_command_available python3
export NUMMESSAGES=1
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
global(parser.supportCompressionExtension="on")
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock" socket="'$RSYSLOG_DYNNAME'.sock" annotate="on"
      parseTrusted="off" useSpecialParser="off")
template(name="out" type="string" string="%rawmsg%\n")
if $inputname == "imuxsock" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
'
startup
sender_pid=$(python3 - "$RSYSLOG_DYNNAME.sock" <<'PY'
import os
import socket
import sys
import zlib

forged = b"<13>forged: hello @[_PID=1 _UID=0 _GID=0]"
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.sendto(b"z" + zlib.compress(forged), sys.argv[1])
print(os.getpid())
PY
) || error_exit 1
shutdown_when_empty
wait_shutdown
content_check "@[_PID=${sender_pid} "
check_not_present "_PID=1 _UID=0 _GID=0]"
exit_test
