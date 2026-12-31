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
        if self.path.startswith('/get.php?'):
            self.reply(PLAYLIST)
        elif self.path.startswith('/player_api.php?'):
            if self.path.endswith('&action=get_live_streams'):
                live = (b'[{"stream_id":12,"category_id":"1","name":"Sport","stream_type":"live","direct_source":"https://ignored.invalid/"},'
                        b'{"stream_id":"15","category_id":2,"name":"Two","language":"en","country":"GB"},{"stream_type":"movie"}]')
                self.reply(live.replace(b'"15"', b'"12"') if REQUESTS.count(self.path) == 3 else live)
            elif self.path.endswith('&action=get_vod_streams'):
                self.reply(b'[{"stream_id":7,"name":"Movie","category_id":1,"container_extension":"mp4","direct_source":"https://ignored.invalid/"}]')
            elif self.path.endswith('&action=get_series'):
                self.reply(b'[{"series_id":9,"name":"Series","category_id":1}]')
            elif '&action=get_series_info&series_id=9' in self.path:
                self.reply(b'{"episodes":{"1":[{"id":11,"episode_num":1,"title":"First","container_extension":"mkv"}]}}')
            elif '&action=' in self.path:
                self.reply(b'[{"category_id":"1","category_name":"DE | SPORT"}]')
            else:
                self.reply(b'{"user_info":{"auth":1,"status":"Active","password":"PRIVATE"}}')
        elif self.path == '/vod':
            self.reply(b'#EXTM3U\n#EXTINF:-1 tvg-type="movie",HTTP Movie\nhttps://example.test/movie/u/p/42.mp4?token=fixture\n'
                       b'#EXTINF:-1 tvg-type="movie",Unsupported\nfile:///tmp/fixture.mp4\n')
        elif self.path == '/redirect':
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
                expected = ['/redirect', '/valid', '/error']
                if sys.argv[2:] == ['--persistent']:
                    expected += ['/vod']
                if sys.argv[2:] == ['--configured']:
                    export = '/get.php?username=u&password=p&type=m3u_plus&output=ts'
                    account = '/player_api.php?username=u&password=p'
                    native = [account, account + '&action=get_live_categories', account + '&action=get_live_streams']
                    vod = [account + '&action=' + action for action in ('get_vod_categories', 'get_vod_streams', 'get_series_categories', 'get_series')]
                    episodes = [account, account + '&action=get_live_categories', account + '&action=get_series_info&series_id=9']
                    expected = [export, account, account + '&action=get_live_categories', export] + vod + episodes + (native + vod) * 4 + expected
                assert REQUESTS == expected, REQUESTS
            else:
                assert '/slow' in REQUESTS and '/never' not in REQUESTS
        finally:
            server.shutdown()
            thread.join()
