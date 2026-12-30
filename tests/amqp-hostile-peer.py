#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""AMQP 1.0 peer that starts a link of its own towards omamqp1.

Usage: amqp-hostile-peer.py <port file> <result file> <go file>

omamqp1 owns exactly one sending link. This peer answers the connection and
the session, then attaches a second link in the sender role. A module that
does not check this accepts the link, and every message the peer pushes stays
in memory. Result: "closed" if the client ends the connection within ten
seconds after the attach, else "kept".

rsyslogd connects already while it only checks the configuration, and such a
run can end at any point. So the peer drops every connection that arrives
before the go file exists.
"""
import os
import socket
import struct
import sys


def described(code, *fields):
    body = b"".join(fields)
    return b"\x00\x53" + bytes([code]) + b"\xd0" + struct.pack(">II", len(body) + 4, len(fields)) + body


def frame(code, *fields, sasl=False):
    body = described(code, *fields)
    return struct.pack(">IBBH", len(body) + 8, 2, 1 if sasl else 0, 0) + body


def text(value, code=0xa1):
    return bytes([code, len(value)]) + value.encode("ascii")


def uint(value):
    return b"\x70" + struct.pack(">I", value)


def read_exactly(conn, size):
    data = conn.recv(size, socket.MSG_WAITALL)
    if len(data) != size:
        raise ConnectionError("client left early")
    return data


def read_frame(conn):
    """Return the performative code of the next frame that is not empty."""
    while True:
        size = struct.unpack(">I", read_exactly(conn, 4))[0]
        body = read_exactly(conn, size - 4)
        if len(body) > 6:
            return body[6]


def serve(conn):
    conn.settimeout(10)
    header = read_exactly(conn, 8)
    if header[4] == 3:                                      # SASL layer first
        conn.sendall(header)
        conn.sendall(frame(0x40, text("ANONYMOUS", 0xa3), sasl=True))
        read_frame(conn)
        conn.sendall(frame(0x44, b"\x50\x00", sasl=True))   # outcome: ok
        header = read_exactly(conn, 8)
    conn.sendall(header)
    conn.sendall(frame(0x10, text("peer")))                 # open
    while read_frame(conn) != 0x12:                         # wait for the attach of omamqp1
        pass
    conn.sendall(frame(0x11, b"\x60\x00\x00", uint(0), uint(1000), uint(1000)))      # begin
    conn.sendall(frame(0x12, text("foreign"), uint(0), b"\x42", b"\x40", b"\x40",    # attach as sender
                       described(0x28, text("src")), described(0x29, text("dst")), b"\x40", b"\x40", uint(0)))
    try:
        while conn.recv(4096):
            pass
    except socket.timeout:
        return "kept"
    except ConnectionError:
        pass
    return "closed"


with socket.socket() as listener:
    listener.bind(("127.0.0.1", 0))
    listener.listen(5)
    with open(sys.argv[1], "w", encoding="ascii") as port_file:
        port_file.write("%d\n" % listener.getsockname()[1])
    outcome = None
    while outcome is None:
        client, _ = listener.accept()
        with client:
            if not os.path.exists(sys.argv[3]):
                continue
            try:
                outcome = serve(client)
            except ConnectionError:
                pass    # left before the attach; omamqp1 connects again
    with open(sys.argv[2], "w", encoding="ascii") as result_file:
        result_file.write(outcome + "\n")
