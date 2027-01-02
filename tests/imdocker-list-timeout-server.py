#!/usr/bin/env python
# SPDX-License-Identifier: Apache-2.0
"""Loopback Docker API fixture with a container list request that stalls.

The first list request returns one container and its log stream starts. The
second list request is accepted but never answered. Only then does the log
stream send more lines, so they arrive while the list request is stalled.
Later list requests are answered. Never contacts a Docker daemon.
"""
from __future__ import print_function
import io
import json
import os
import struct
import sys
import threading
try:
    from http.server import BaseHTTPRequestHandler, HTTPServer
    from socketserver import ThreadingMixIn
except ImportError:
    from BaseHTTPServer import BaseHTTPRequestHandler, HTTPServer
    from SocketServer import ThreadingMixIn

CONTAINER_ID = 'c' * 64
stalled = threading.Event()
never = threading.Event()
lock = threading.Lock()
list_requests = [0]


class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def send_lines(self, first, count):
        for i in range(first, first + count):
            payload = 'msgnum:{:08d}:\n'.format(i).encode('ascii')
            data = struct.pack('>BxxxI', 1, len(payload)) + payload
            self.wfile.write('{:x}\r\n'.format(len(data)).encode('ascii') + data + b'\r\n')
        self.wfile.flush()

    def do_GET(self):
        endpoint = self.path.split('?', 1)[0]
        self.close_connection = True
        if endpoint == '/v1.27/containers/json':
            with lock:
                list_requests[0] += 1
                number = list_requests[0]
            if number == 2:
                stalled.set()
                never.wait()
            body = json.dumps([{'Id': CONTAINER_ID, 'Names': ['/timeout-fixture'],
                                'Image': 'fixture', 'ImageID': 'fixture',
                                'Created': 1, 'Labels': {}}]).encode('ascii')
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(body)
            self.wfile.flush()
        elif endpoint == '/v1.27/containers/' + CONTAINER_ID + '/logs':
            self.send_response(200)
            self.send_header('Content-Type', 'application/vnd.docker.raw-stream')
            self.send_header('Transfer-Encoding', 'chunked')
            self.send_header('Connection', 'close')
            self.end_headers()
            self.send_lines(0, 5)
            stalled.wait()
            self.send_lines(5, 5)
            never.wait()
        else:
            self.send_error(404)


class Server(ThreadingMixIn, HTTPServer):
    daemon_threads = True


server = Server(('127.0.0.1', 0), Handler)
with io.open(sys.argv[1] + '.tmp', 'w', encoding='ascii') as output:
    output.write(u'{}'.format(server.server_address[1]))
os.rename(sys.argv[1] + '.tmp', sys.argv[1])
server.serve_forever()
