# SPDX-License-Identifier: GPL-3.0-or-later
import http.server
import subprocess
import sys
import threading

requests = []
account = (b'{"server_info":{"flags":[true,null,3]},"user_info":{"auth":1,'
           b'"password":"private","status":"Active","exp_date":"1800000000",'
           b'"active_cons":"1","max_connections":2,"allowed_output_formats":["ts","m3u8"]}}')
categories = (b'[{"category_id":"7","category_name":"Sport"},'
              br'{"category_name":"K\u00fcche","category_id":8}]')


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        requests.append(self.path)
        case = self.path.split('/')[1]
        status = {'redirect': 302, 'unauthorized': 401}.get(case, 200)
        self.send_response(status)
        if status == 302:
            self.send_header('Location', '/active/')
        self.end_headers()
        if '&action=' in self.path:
            self.wfile.write(categories.replace(b':8}', b':7}') if case == 'duplicate' else categories)
            return
        self.wfile.write({
            'denied': b'{"user_info":{"auth":"0","status":"Active"}}',
            'expired': b'{"user_info":{"auth":1,"status":"Expired","exp_date":null}}',
            'invalid': b'{"user_info":{"auth":1,"auth":0}}',
            'overflow': b'{"user_info":{"auth":1,"active_cons":"18446744073709551616"}}',
            'oversize': account + b' ' * 65536,
        }.get(case, account))


with http.server.HTTPServer(('127.0.0.1', 0), Handler) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        subprocess.run([sys.argv[1], f'http://127.0.0.1:{server.server_port}'], check=True, timeout=30)
    finally:
        server.shutdown()

expected = []
for case in ('active', 'denied', 'expired', 'duplicate', 'redirect', 'oversize',
             'invalid', 'overflow', 'unauthorized'):
    path = f'/{case}/player_api.php?username=a%2Bb&password=x%26y'
    expected.append(path)
    if case in ('active', 'duplicate'):
        expected.append(path + '&action=get_live_categories')
assert requests == expected
print('Xtream provider fixture: PASS')
