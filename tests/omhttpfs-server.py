# SPDX-License-Identifier: Apache-2.0
"""Record the APPEND and CREATE sequence for each test file.

The first APPEND needs a CREATE. Only the existing file should get a second
APPEND. Omit Content-Type to exercise replies without optional headers.
"""
import io
import json
import os
import sys
try:
    from http.server import BaseHTTPRequestHandler, HTTPServer
except ImportError:
    from BaseHTTPServer import BaseHTTPRequestHandler, HTTPServer


class Handler(BaseHTTPRequestHandler):
    def respond(self, status, body):
        self.rfile.read(int(self.headers.get('Content-Length', 0)))
        self.send_response(status)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def filename(self):
        name = self.path.split('?', 1)[0].split('/')[-1]
        with open(sys.argv[2], 'a') as log:
            log.write('%s %s\n' % (self.command, name))
        return name

    def do_POST(self):
        name = self.filename()
        self.respond(200 if name in created else 404, b'')

    def do_PUT(self):
        name = self.filename()
        created.add(name)
        errors = {'empty': {}, 'missing': {'message': None}, 'wrong': {'exception': 42},
                  'exists': {'exception': 'FileAlreadyExistsException'}}
        self.respond(500, json.dumps({'RemoteException': errors[name]}).encode('ascii'))


created = set()
server = HTTPServer(('127.0.0.1', 0), Handler)
with io.open(sys.argv[1] + '.tmp', 'w', encoding='ascii') as output:
    output.write(u'{}'.format(server.server_address[1]))
os.rename(sys.argv[1] + '.tmp', sys.argv[1])
server.serve_forever()
