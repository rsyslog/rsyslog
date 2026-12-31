#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""TLS server for the certificate tests of omrabbitmq.

Usage: omrabbitmq-tls-stub.py PORT_FILE RESULT_FILE CERT KEY

Listens on a free port of 127.0.0.1 and writes its number to PORT_FILE. For each
connection it adds one line to RESULT_FILE: "got-data" if the client sent data
after the TLS handshake, which means that it accepted the certificate, else
"refused". It does not speak AMQP.
"""
import os
import socket
import ssl
import sys

port_file, result_file, cert, key = sys.argv[1:5]
context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(cert, key)
server = socket.socket()
server.bind(("127.0.0.1", 0))
server.listen(5)
with open(port_file + ".tmp", "w") as out:
    out.write(str(server.getsockname()[1]))
os.rename(port_file + ".tmp", port_file)
while True:
    conn, _ = server.accept()
    conn.settimeout(10)
    try:
        conn = context.wrap_socket(conn, server_side=True)
        result = "got-data" if conn.recv(8) else "refused"
    except (ssl.SSLError, OSError):
        result = "refused"
    with open(result_file, "a") as out:
        out.write(result + "\n")
    conn.close()
