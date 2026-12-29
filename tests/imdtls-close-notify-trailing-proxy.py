#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""UDP relay for imdtls-close-notify-trailing.sh.

Relays DTLS datagrams between one client and the imdtls listener. After it
forwards a client record of content type 21 (alert, which is what the
client's close_notify is), it sends one extra non-DTLS datagram to the server
from the same source address, so the server socket has unread data after the
peer closed the session.
"""
import select
import socket
import sys
import time

server_port = int(sys.argv[1])
lifetime = float(sys.argv[2]) if len(sys.argv) > 2 else 30
listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
listener.bind(("127.0.0.1", 0))
upstream = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
upstream.bind(("127.0.0.1", 0))
upstream.connect(("127.0.0.1", server_port))
print(f"PORT {listener.getsockname()[1]}", flush=True)
client = None
trailing_sent = False
until = time.monotonic() + lifetime
while time.monotonic() < until:
    ready, _, _ = select.select([listener, upstream], [], [], 0.2)
    for sock in ready:
        if sock is listener:
            data, peer = listener.recvfrom(65535)
            if client is None:
                client = peer
            upstream.send(data)
            if data and data[0] == 21 and not trailing_sent:
                time.sleep(0.05)
                upstream.send(b"trailing datagram after close_notify")
                trailing_sent = True
                print("TRAILING SENT", flush=True)
        else:
            try:
                data = upstream.recv(65535)
            except ConnectionRefusedError:
                continue
            if client:
                listener.sendto(data, client)
