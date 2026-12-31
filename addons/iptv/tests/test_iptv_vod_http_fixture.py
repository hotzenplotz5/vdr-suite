"""Disposable range origin, no external service or real provider media."""
import http.server
import subprocess
import sys
import threading

LENGTH = 2 * 1024 * 1024 + 57
PREFIX = b'\x00\x00\x00\x18ftypisom'
DATA = PREFIX + bytes(i % 251 for i in range(len(PREFIX), LENGTH))
REQUESTS = []


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        field = self.headers.get('Range', '')
        REQUESTS.append((self.path, field))
        if self.path == '/no-range':
            self.send_response(200)
            self.send_header('Content-Length', str(LENGTH))
            self.end_headers()
            return
        assert field.startswith('bytes='), field
        first, last = map(int, field[6:].split('-'))
        self.send_response(206)
        content_first = first + 1 if self.path == '/bad-range' else first
        self.send_header('Content-Range', f'bytes {content_first}-{last}/{LENGTH}')
        self.send_header('Content-Length', str(last-first+1))
        self.send_header('ETag', '"new"' if self.path == '/changed' and first else '"fixture"')
        self.end_headers()
        try:
            self.wfile.write(b'x'*(last-first+1) if self.path == '/wrong-format' else DATA[first:last+1])
        except (BrokenPipeError, ConnectionResetError):
            pass


if __name__ == '__main__':
    with http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            subprocess.run([sys.argv[1], f'http://127.0.0.1:{server.server_port}'], check=True, timeout=30)
            movie = [field for path, field in REQUESTS if path == '/movie?token=private']
            assert movie == ['bytes=0-31', 'bytes=17-2000000',
                             f'bytes={LENGTH-57}-{LENGTH-1}',
                             f'bytes=0-{LENGTH-1}', f'bytes=0-{LENGTH-1}'], movie
        finally:
            server.shutdown()
            thread.join()
