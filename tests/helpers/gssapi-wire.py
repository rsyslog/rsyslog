# SPDX-License-Identifier: Apache-2.0
"""Relay a single test connection unchanged and inspect its Kerberos Wrap tokens."""

import argparse
import select
import socket
import time
import zlib
from pathlib import Path


def check_compressed_frame(token):
    # RFC 4121 integrity Wrap bodies hold application bytes and a checksum,
    # possibly right-rotated. Undo that rotation before inspecting TCP framing.
    body = token[16:]
    rotation = int.from_bytes(token[6:8], "big") % len(body)
    body = body[rotation:] + body[:rotation]
    checksum_length = int.from_bytes(token[4:6], "big")
    count, data = body[:-checksum_length].split(b" ", 1)
    if int(count) != len(data) or data[:1] != b"z" or b"explicit: compressible-" not in zlib.decompress(data[1:]):
        raise ValueError("expected an octet-counted compressed syslog message")


def check_tokens(wire, sealed, octet_zlib):
    # MIT Kerberos mutual authentication emits one initiator context token.
    # After that, every sender record must be an RFC 4121 Wrap token.
    records = 0
    pos = 0
    while pos < len(wire):
        size = int.from_bytes(wire[pos:pos + 4], "big")
        pos += 4
        if size == 0 or pos + size > len(wire):
            raise ValueError("incomplete or empty GSS token")
        token = wire[pos:pos + size]
        if records == 0:
            if token[0] != 0x60:
                raise ValueError("missing initial GSS context token")
        elif len(token) < 16 or token[:2] != b"\x05\x04" or bool(token[2] & 2) != sealed:
            raise ValueError(f"invalid Wrap header or protection mode (expected sealed={sealed})")
        elif octet_zlib:
            check_compressed_frame(token)
        records += 1
        pos += size
    if records < 2:
        raise ValueError("no wrapped data reached the listener")
    print(f"wraps={records - 1} sealed={str(sealed).lower()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", type=int)
    parser.add_argument("portfile", type=Path)
    parser.add_argument("mode", choices=("integrity", "encryption"))
    parser.add_argument("--delay-first-request", action="store_true")
    parser.add_argument("--delay-first-reply", action="store_true")
    parser.add_argument("--octet-zlib", action="store_true")
    args = parser.parse_args()
    delay_request = args.delay_first_request
    delay_reply = args.delay_first_reply
    wire = bytearray()
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        args.portfile.write_text(str(listener.getsockname()[1]), encoding="ascii")
        client, _ = listener.accept()
        with client, socket.create_connection(("127.0.0.1", args.port)) as server:
            peers = {client: server, server: client}
            while client in peers:
                readable, _, _ = select.select(list(peers), [], [], 60)
                if not readable:
                    raise TimeoutError("no GSS traffic from either endpoint")
                for sock in readable:
                    chunk = sock.recv(65536)
                    if not chunk:
                        peers.pop(sock).shutdown(socket.SHUT_WR)
                        continue
                    if sock is client:
                        # One AP-REQ and sixteen short messages fit comfortably within this limit.
                        if len(wire) + len(chunk) > 1024 * 1024:
                            raise ValueError("unexpected test capture size")
                        if delay_request:
                            # The acceptor is already connected. Delay the genuine AP-REQ
                            # past the 1 s pre-reset value without changing its bytes.
                            time.sleep(2)
                            delay_request = False
                        wire.extend(chunk)
                    elif delay_reply:
                        # Hold the first real AP-REP beyond the earlier config's
                        # 1 s timeout, well inside the final/default 10 s timeout.
                        time.sleep(2)
                        delay_reply = False
                    peers[sock].sendall(chunk)
    if delay_request or delay_reply:
        raise ValueError("the expected context-establishment exchange was incomplete")
    check_tokens(wire, sealed=args.mode == "encryption", octet_zlib=args.octet_zlib)


if __name__ == "__main__":
    main()
