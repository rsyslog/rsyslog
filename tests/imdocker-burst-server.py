#!/usr/bin/env python
# SPDX-License-Identifier: Apache-2.0
"""Loopback Docker API fixture for log frames; never contacts a Docker daemon.

The log stream uses HTTP chunked encoding, as Docker does. libcurl passes each
HTTP chunk to the write callback separately, so the chunk boundaries below cut
the frames at fixed places without any timing assumption.
"""
from __future__ import print_function
import io
import json
import os
import struct
import sys
try:
    from http.server import BaseHTTPRequestHandler, HTTPServer
except ImportError:
    from BaseHTTPServer import BaseHTTPRequestHandler, HTTPServer

CONTAINER_ID = 'b' * 64
HEADER_SIZE = 8
FULL_FRAME = 16 * 1024


def frame(payload):
    return struct.pack('>BxxxI', 1, len(payload)) + payload


def numbered(first, count):
    return b''.join(frame('msgnum:{:08d}:\n'.format(i).encode('ascii'))
                    for i in range(first, first + count))


def log_chunks():
    # many complete frames in one chunk
    yield numbered(0, 500)
    # a header cut at every possible position, with frames before and after it
    num = 500
    for cut in range(1, HEADER_SIZE):
        data = numbered(num, 20)
        pos = 10 * (len(data) // 20) + cut
        yield data[:pos]
        yield data[pos:]
        num += 20
    # a payload cut in the middle
    data = numbered(num, 2)
    yield data[:HEADER_SIZE + 5]
    yield data[HEADER_SIZE + 5:]
    # a long line: the full-sized frame has no newline and must be joined with
    # the next one, also when its header was cut
    data = frame(b'x' * FULL_FRAME) + frame(b'long-end\n')
    yield data[:4]
    yield data[4:]
    # a short frame without newline is a message of its own, also when its
    # header was cut
    data = frame(b'no-newline') + frame(b'last\n')
    yield data[:4]
    yield data[4:]


class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        endpoint = self.path.split('?', 1)[0]
        # the server handles one connection at a time
        self.close_connection = True
        if endpoint == '/v1.27/containers/json':
            body = json.dumps([{'Id': CONTAINER_ID, 'Names': ['/burst-fixture'],
                                'Image': 'fixture', 'ImageID': 'fixture',
                                'Created': 1, 'Labels': {}}]).encode('ascii')
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(body)
        elif endpoint == '/v1.27/containers/' + CONTAINER_ID + '/logs':
            self.send_response(200)
            self.send_header('Content-Type', 'application/vnd.docker.raw-stream')
            self.send_header('Transfer-Encoding', 'chunked')
            self.send_header('Connection', 'close')
            self.end_headers()
            for chunk in log_chunks():
                self.wfile.write('{:x}\r\n'.format(len(chunk)).encode('ascii') + chunk + b'\r\n')
            self.wfile.write(b'0\r\n\r\n')
        else:
            self.send_error(404)
            return
        self.wfile.flush()


server = HTTPServer(('127.0.0.1', 0), Handler)
with io.open(sys.argv[1] + '.tmp', 'w', encoding='ascii') as output:
    output.write(u'{}'.format(server.server_address[1]))
os.rename(sys.argv[1] + '.tmp', sys.argv[1])
server.serve_forever()
