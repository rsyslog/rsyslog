#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Forward DTLS datagrams both ways; send one client datagram several times.

usage: imdtls-duplicate-datagram-proxy.py <server-port> <datagram-number> <copies>

The client datagram with the given number (counted from 1) is sent to the
server <copies> times in a row, as a retransmission that overtakes the
server's answer would arrive. Everything else is forwarded unchanged.
"""
import select
import socket
import sys
import time

server_port = int(sys.argv[1])
duplicate_at = int(sys.argv[2])
copies = int(sys.argv[3])
listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
listener.bind(("127.0.0.1", 0))
upstream = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
upstream.bind(("127.0.0.1", 0))
upstream.connect(("127.0.0.1", server_port))
print(f"PORT {listener.getsockname()[1]}", flush=True)
client = None
count = 0
until = time.monotonic() + 120
while time.monotonic() < until:
    ready, _, _ = select.select([listener, upstream], [], [], 0.2)
    for sock in ready:
        if sock is listener:
            data, client = listener.recvfrom(65535)
            count += 1
            sent = copies if count == duplicate_at else 1
            for _ in range(sent):
                upstream.send(data)
            print(f"CLIENT {count} sent={sent} len={len(data)}", flush=True)
        else:
            try:
                data = upstream.recv(65535)
            except OSError as err:
                print(f"SERVER-ERROR {err}", flush=True)
                continue
            if client:
                listener.sendto(data, client)
                print(f"SERVER len={len(data)}", flush=True)
