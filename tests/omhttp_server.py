# Provide deterministic retry bodies and a reserved, unavailable primary port
# so the batch tests can distinguish response truncation and failover routing.
import argparse
import json
import os
import zlib
import base64
import random
import socket
import time

try:
    from urllib.parse import parse_qs, urlsplit
except ImportError:
    from urlparse import parse_qs, urlsplit  # Python 2

now = getattr(time, 'monotonic', time.time)

try:
    from BaseHTTPServer import BaseHTTPRequestHandler, HTTPServer  # Python 2
except ImportError:
    from http.server import BaseHTTPRequestHandler, HTTPServer  # Python 3

# Keep track of data received at each path
data = {}

metadata = {'posts': 0, 'fail_after': 0, 'fail_every': -1, 'decompress': False, 'userpwd': ''}


class MyHandler(BaseHTTPRequestHandler):
    """
    POST'd data is kept in the data global dict.
    Keys are the path, values are the raw received data.
    Two post requests to <host>:<port>/post/endpoint means data looks like...
        {"/post/endpoint": ["{\"msgnum\":\"00001\"}", "{\"msgnum\":\"00001\"}"]}

    GET requests return all data posted to that endpoint as a json list.
    Note that rsyslog usually sends escaped json data, so some parsing may be needed.
    A get request for <host>:<post>/post/endpoint responds with...
        ["{\"msgnum\":\"00001\"}", "{\"msgnum\":\"00001\"}"]
    """

    def validate_auth(self):
        # header format for basic authentication
        # 'Authorization: Basic <base 64 encoded uid:pwd>'
        if 'Authorization' not in self.headers:
            self.send_response(401)
            self.end_headers()
            self.wfile.write(b'missing "Authorization" header')
            return False

        auth_header = self.headers['Authorization']
        _, b64userpwd = auth_header.split()
        userpwd = base64.b64decode(b64userpwd).decode('utf-8')
        if userpwd != metadata['userpwd']:
            self.send_response(401)
            self.end_headers()
            self.wfile.write(b'invalid auth: {0}'.format(userpwd))
            return False

        return True

    def do_POST(self):
        metadata['posts'] += 1

        if metadata['userpwd']:
            if not self.validate_auth():
                return

        if metadata['fail_interval_start'] != -1 and metadata['fail_interval_stop'] != -1:
            if metadata['fail_interval_base_time'] is None:
                metadata['fail_interval_base_time'] = now()
            time_since_start = now() - metadata['fail_interval_base_time']
            if metadata['fail_interval_start'] <= time_since_start <= metadata['fail_interval_stop']:
                if metadata['fail_with_delay_secs']:
                    print("sleeping for: {0}".format(metadata['fail_with_delay_secs']))
                    time.sleep(metadata['fail_with_delay_secs'])
                code = metadata['fail_with'] if metadata['fail_with'] else 500
                self.send_response(code)
                self.end_headers()
                self.wfile.write(b'INTERVAL FAILURE')
                return

        if metadata['fail_with_400_after'] != -1 and metadata['posts'] > metadata['fail_with_400_after']:
            if metadata['fail_with_delay_secs']:
                print("sleeping for: {0}".format(metadata['fail_with_delay_secs']))
                time.sleep(metadata['fail_with_delay_secs'])
            self.send_response(400)
            self.end_headers()
            self.wfile.write(b'BAD REQUEST')
            return

        if metadata['fail_with_401_or_403_after'] != -1 and metadata['posts'] > metadata['fail_with_401_or_403_after']:
            status = random.choice([401, 403])
            self.send_response(status)
            self.end_headers()
            self.wfile.write(b'BAD REQUEST')
            return

        if metadata['posts'] == 4 and metadata.get('redirect_fourth'):
            self.send_response(307)
            self.end_headers()
            return

        if metadata['posts'] > 1 and metadata['fail_every'] != -1 and metadata['posts'] % metadata['fail_every'] == 0:
            if metadata['fail_with_delay_secs']:
                print("sleeping for: {0}".format(metadata['fail_with_delay_secs']))
                time.sleep(metadata['fail_with_delay_secs'])
            code = metadata['fail_with'] if metadata['fail_with'] else 500
            self.send_response(code)
            self.end_headers()
            self.wfile.write(metadata['fail_body'])
            return

        content_length = int(self.headers['Content-Length'] or 0)
        raw_data = self.rfile.read(content_length)

        if metadata['decompress']:
            post_data = zlib.decompress(raw_data, 31)
        else:
            post_data = raw_data

        if metadata['fail_msgnum_400'] and metadata['fail_msgnum_400'].encode('utf-8') in post_data:
            self.send_response(400)
            self.end_headers()
            self.wfile.write(b'BAD REQUEST')
            return

        if self.path not in data:
            data[self.path] = []
        data[self.path].append(post_data.decode('utf-8'))

        res = json.dumps({'msg': 'ok'}).encode('utf8')

        self.send_response(200)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', len(res))
        self.end_headers()

        self.wfile.write(res)
        return

    def do_GET(self):
        # Opt-in fixture for fmhttp: mirror echo-get.php's decoded content
        # response without requiring the shared public testbench endpoint.
        if metadata.get('echo_get') and self.path.split('?', 1)[0] == '/testbench/echo-get.php':
            path = urlsplit(self.path)
            content = parse_qs(path.query, keep_blank_values=True).get('content', [''])[-1]
            res = content if isinstance(content, bytes) else content.encode('utf8')
            self.send_response(200)
            self.send_header('Content-Type', 'text/plain; charset=utf-8')
            self.send_header('Content-Length', len(res))
            self.end_headers()
            self.wfile.write(res)
            return

        if self.path in data:
            result = data[self.path]
        else:
            result = []

        res = json.dumps(result).encode('utf8')

        self.send_response(200)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', len(res))
        self.end_headers()

        self.wfile.write(res)
        return


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Archive and delete core app log files')
    parser.add_argument('-p', '--port', action='store', type=int, default=8080, help='port')
    parser.add_argument('--port-file', action='store', type=str, default='', help='file to store listen port number')
    parser.add_argument('--echo-get', action='store_true', help='echo the content query parameter for fmhttp tests')
    parser.add_argument('-i', '--interface', action='store', type=str, default='localhost', help='port')
    parser.add_argument('--redirect-fourth', action='store_true', default=False)
    parser.add_argument('--fail-after', action='store', type=int, default=0, help='start failing after n posts')
    parser.add_argument('--fail-every', action='store', type=int, default=-1, help='fail every n posts')
    parser.add_argument('--fail-with', action='store', type=int, default=500, help='on failure, fail with this code')
    parser.add_argument('--fail-with-400-after', action='store', type=int,
                        default=-1, help='fail with 400 after n posts')
    parser.add_argument('--fail-with-401-or-403-after', action='store', type=int,
                        default=-1, help='fail with 401 or 403 after n posts')
    parser.add_argument('--fail-msgnum-400', action='store', default='',
                        help='fail with 400 when the raw post body contains this message number')
    parser.add_argument('--fail-with-delay-secs', action='store', type=int, default=0, help='fail with n secs of delay')
    parser.add_argument('--fail-interval-start', action='store', type=int,
                        default=-1, help='start failing after n seconds from the first POST')
    parser.add_argument('--fail-interval-stop', action='store', type=int,
                        default=-1, help='stop failing after n seconds from the first POST')
    parser.add_argument('--decompress', action='store_true', default=False, help='decompress posted data')
    parser.add_argument('--userpwd', action='store', default='', help='only accept this user:password combination')
    parser.add_argument('--large-failure', action='store_true', help='return a long retry response')
    parser.add_argument('--offline-port-file', default='', help='reserve an unavailable primary server port')
    args = parser.parse_args()
    metadata['fail_body'] = b'X' * 8192 if args.large_failure else b'INTERNAL ERROR'
    if args.offline_port_file:
        offline = socket.socket()
        offline.bind(('127.0.0.1', 0))
        with open(args.offline_port_file, 'w') as port_file:
            port_file.write(str(offline.getsockname()[1]))
    metadata['echo_get'] = args.echo_get
    metadata['fail_after'] = args.fail_after
    metadata['fail_every'] = args.fail_every
    metadata['fail_with'] = args.fail_with
    metadata['fail_with_400_after'] = args.fail_with_400_after
    metadata['fail_with_401_or_403_after'] = args.fail_with_401_or_403_after
    metadata['fail_msgnum_400'] = args.fail_msgnum_400
    metadata['fail_with_delay_secs'] = args.fail_with_delay_secs
    metadata['fail_interval_start'] = args.fail_interval_start
    metadata['fail_interval_stop'] = args.fail_interval_stop
    metadata['fail_interval_base_time'] = None
    metadata['redirect_fourth'] = args.redirect_fourth
    metadata['decompress'] = args.decompress
    metadata['userpwd'] = args.userpwd
    server = HTTPServer((args.interface, args.port), MyHandler)
    lstn_port = server.server_address[1]
    pid = os.getpid()
    print('starting omhttp test server at {interface}:{port} with pid {pid}'
          .format(interface=args.interface, port=lstn_port, pid=pid))
    if args.port_file != '':
        with open(args.port_file, "w") as f:
            f.write(str(lstn_port))
    server.serve_forever()
