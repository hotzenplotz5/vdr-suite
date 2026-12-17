"""Exercise the actual libcurl refresh path against a disposable loopback HTTP server."""
import gzip
import http.server
import subprocess
import sys
import threading
import time

PLAYLIST = b'#EXTM3U\n#EXTINF:-1 tvg-id="news",News\nhttp://example.test/stream?token=fixture\n'
REQUESTS = []


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def reply(self, body, status=200, **headers):
        self.send_response(status)
        for name, value in headers.items():
            self.send_header(name, str(value))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        REQUESTS.append(self.path)
        if self.path == '/redirect':
            self.reply(b'', 302, Location='/valid')
        elif self.path == '/valid':
            self.reply(PLAYLIST)
        elif self.path == '/error':
            self.reply(PLAYLIST, 403)
        elif self.path == '/partial':
            self.reply(PLAYLIST, 206)
        elif self.path == '/truncated':
            self.reply(PLAYLIST, **{'Content-Length': len(PLAYLIST) + 10})
        elif self.path == '/compressed':
            self.reply(gzip.compress(PLAYLIST + b'x' * 1000), **{'Content-Encoding': 'gzip'})
        elif self.path == '/hls':
            self.reply(b'#EXTM3U\n#EXT-X-TARGETDURATION:5\n#EXTINF:5,Segment\npart.ts\n')
        elif self.path == '/empty':
            self.reply(b'#EXTM3U\n')
        elif self.path == '/bad-redirect':
            self.reply(b'', 302, Location='file:///not-an-http-source')
        elif self.path == '/slow':
            self.send_response(200)
            self.end_headers()
            try:
                for _ in range(100):
                    self.wfile.write(b'# slow\n')
                    self.wfile.flush()
                    time.sleep(0.05)
            except (BrokenPipeError, ConnectionResetError):
                pass
        else:
            self.reply(b'', 404)


if __name__ == '__main__':
    with http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            subprocess.run([sys.argv[1], f'http://127.0.0.1:{server.server_port}'],
                           check=True, timeout=20)
            if sys.argv[2:] in (['--persistent'], ['--configured']):
                assert REQUESTS == ['/redirect', '/valid', '/error'], REQUESTS
            else:
                assert '/slow' in REQUESTS and '/never' not in REQUESTS
        finally:
            server.shutdown()
            thread.join()
