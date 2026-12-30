#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""TLS clients for imtcp-tls-ossl-errqueue-isolation.sh.

Plays a permitted syslog sender and a peer that rsyslogd refuses. The refused
peer completes the TLS 1.3 handshake and sends, together with its last
handshake flight, one application-data record that does not decrypt. rsyslogd
meets that record while it shuts the refused session down.

Every message of the permitted sender is awaited in rsyslogd's output file
before the next step, so a session that rsyslogd closed is noticed by the
message that follows: it does not arrive and the session reports end of
stream instead. Exit status 0 means all messages were delivered over the one
session, 77 that the Python ssl module or rsyslogd's TLS library cannot do
TLS 1.3.
"""

import socket
import ssl
import sys
import time

if len(sys.argv) != 10:
    raise SystemExit(
        "usage: imtcp-tls-ossl-errqueue-isolation.py <port> <ca> <cert> <key> "
        "<refused-cert> <refused-key> <outfile> <refusals> <nummessages>")
PORT = int(sys.argv[1])
CA_FILE, CERT, KEY, REFUSED_CERT, REFUSED_KEY, OUT_FILE = sys.argv[2:8]
REFUSALS = int(sys.argv[8])
NUM_MESSAGES = int(sys.argv[9])
# Upper bound for a connect and for one message to show up in the output file.
# It only limits how long a failure takes; nothing waits for it on success.
MAX_WAIT = 60
# TLS record header: application_data, legacy version 1.2, 32 octets follow
BROKEN_RECORD = bytes([0x17, 0x03, 0x03, 0x00, 0x20]) + b"A" * 32

if not getattr(ssl, "HAS_TLSv1_3", False) or not hasattr(ssl, "TLSVersion"):
    print("TLS 1.3 not supported by the Python ssl module")
    sys.exit(77)

sent = 0


def fail(reason):
    print(f"FAIL: {reason}", flush=True)
    sys.exit(1)


def connect_permitted():
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname = False
    context.load_verify_locations(CA_FILE)
    context.load_cert_chain(CERT, KEY)
    sock = socket.create_connection(("127.0.0.1", PORT), timeout=MAX_WAIT)
    return context.wrap_socket(sock)


def connect_refused():
    """Handshake as the non-permitted peer, send the broken record, wait to be disconnected."""
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE
    context.load_cert_chain(REFUSED_CERT, REFUSED_KEY)

    sock = socket.create_connection(("127.0.0.1", PORT), timeout=MAX_WAIT)
    from_server, to_server = ssl.MemoryBIO(), ssl.MemoryBIO()
    tls = context.wrap_bio(from_server, to_server)
    while True:
        try:
            tls.do_handshake()
            break
        except ssl.SSLWantReadError:
            sock.sendall(to_server.read())
            data = sock.recv(65536)
            if not data:
                fail("refused peer: connection closed during the TLS handshake")
            from_server.write(data)
    # One write, so that the record is there when rsyslogd, having seen the
    # certificate, shuts the session down.
    sock.sendall(to_server.read() + BROKEN_RECORD)
    try:
        while sock.recv(65536):
            pass
    except ConnectionResetError:
        pass
    sock.close()


def delivered():
    try:
        with open(OUT_FILE, "rb") as out:
            return out.read().count(b"\n")
    except FileNotFoundError:
        return 0


def log(session, what):
    """Send the next message and wait until rsyslogd has written it."""
    global sent
    try:
        session.sendall(b"<167>Mar  1 01:00:00 172.20.245.8 tag msgnum:%08d:\n" % sent)
    except OSError as exc:
        fail(f"{what}: message {sent} could not be sent, rsyslogd closed the session: {exc!r}")
    sent += 1
    deadline = time.monotonic() + MAX_WAIT
    session.settimeout(0.05)
    while delivered() < sent:
        if time.monotonic() > deadline:
            fail(f"{what}: message {sent - 1} was not delivered")
        # rsyslogd sends nothing on a healthy session: this read paces the
        # loop and returns early only when the session has been closed
        try:
            closed = session.recv(1) == b""
        except socket.timeout:
            closed = False
        except OSError:
            closed = True
        if closed:
            fail(f"{what}: rsyslogd closed the session")
    session.settimeout(MAX_WAIT)


# The first message after a refusal makes rsyslogd read the session until no
# data is left; the second one shows whether the session survived that.
session = connect_permitted()
if session.version() != "TLSv1.3":
    # both sides offer their highest version, so rsyslogd's library lacks it
    print(f"TLS 1.3 not supported by rsyslogd's TLS library, got {session.version()}")
    sys.exit(77)
log(session, "before any refused peer")
for refusal in range(1, REFUSALS + 1):
    connect_refused()
    log(session, f"after refused peer {refusal}")
    log(session, f"after refused peer {refusal}")
while sent < NUM_MESSAGES:
    log(session, "final messages")
try:
    session.unwrap()
except OSError:
    pass
session.close()
print(f"OK: {sent} messages delivered", flush=True)
