#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Robson Pereira.
"""Check the imrelp session limit with real RELP sessions.

usage: imrelp-maxsessions.py PORT[,PORT...] LIMIT

Open LIMIT sessions, spread over all given ports. Each must complete the RELP
open. One more connection to each port must then be closed by the server. After
one session is closed, a new one must be accepted again.
"""

import socket
import sys
import time

TIMEOUT = 60  # only an upper bound for overloaded machines, never waited for
OFFERS = b"relp_version=0\ncommands=syslog\n"


def try_open(port):
    """Return a socket with an open RELP session or None if refused."""
    sock = socket.create_connection(("127.0.0.1", port), timeout=TIMEOUT)
    response = b""
    try:
        sock.sendall(b"1 open %d %s\n" % (len(OFFERS), OFFERS))
        while b"200 OK" not in response:
            chunk = sock.recv(4096)
            if not chunk:
                break
            response += chunk
    except (ConnectionResetError, BrokenPipeError):
        pass
    if b"200 OK" in response:
        return sock
    sock.close()
    if response:
        sys.exit("FAIL: unexpected response to RELP open: %r" % response)
    return None


def main():
    ports = [int(port) for port in sys.argv[1].split(",")]
    limit = int(sys.argv[2])

    sessions = []
    for i in range(limit):
        sock = try_open(ports[i % len(ports)])
        if sock is None:
            sys.exit("FAIL: session %d of %d was refused" % (i + 1, limit))
        sessions.append(sock)

    for port in ports:
        if try_open(port) is not None:
            sys.exit("FAIL: port %d accepted a session above the limit of %d" % (port, limit))

    # The server needs a moment to notice the close, so retry until the deadline.
    sessions.pop().close()
    deadline = time.monotonic() + TIMEOUT
    while try_open(ports[0]) is None:
        if time.monotonic() > deadline:
            sys.exit("FAIL: no new session accepted after one was closed")
        time.sleep(0.05)
    print("session limit %d OK" % limit)


if __name__ == "__main__":
    main()
