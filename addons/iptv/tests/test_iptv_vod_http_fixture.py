"""Disposable range origin, no external service or real provider media."""
import http.server
import subprocess
import sys
import threading
import time

LENGTH = 2 * 1024 * 1024 + 57
PREFIX = b'\x00\x00\x00\x18ftypisom'
DATA = PREFIX + bytes(i % 251 for i in range(len(PREFIX), LENGTH))
REQUESTS = []

def ebml(doctype):
    # EBML header with version and a DocType child, not an extension/MIME hint.
    children = b'\x42\x86\x81\x01\x42\x82' + bytes([0x80 | len(doctype)]) + doctype
    return b'\x1a\x45\xdf\xa3' + bytes([0x80 | len(children)]) + children

PREFIXES = {
    '/webm': ebml(b'webm'),
    '/mkv': ebml(b'matroska'),
    '/acquire-mkv': ebml(b'matroska'),
    '/acquire-webm': ebml(b'webm'),
    '/unknown-ebml': ebml(b'unknown'),
    '/truncated-ebml': b'\x1a\x45\xdf\xa3\x42\x00' + ebml(b'webm'),
    '/unknown-size-ebml': b'\x1a\x45\xdf\xa3\xff' + ebml(b'webm'),
    '/fake-doctype': b'\x1a\x45\xdf\xa3\x88\x42\x86\x85\x01webm',
    '/duplicate-doctype': b'\x1a\x45\xdf\xa3\x8e' + b'\x42\x82\x84webm' * 2,
}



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
        self.send_header('ETag', '"new"' if (self.path == '/changed' and first or self.path == '/acquire-changed' and last > 511) else '"fixture"')
        self.end_headers()
        try:
            prefix = PREFIXES.get(self.path)
            data = DATA if prefix is None else prefix + DATA[len(prefix):]
            if self.path in ('/runtime-cancel', '/runtime-stop') and last > 511:
                for pos in range(first, last+1, 64*1024):
                    self.wfile.write(data[pos:min(last+1,pos+64*1024)])
                    self.wfile.flush()
                    time.sleep(0.06)
            elif self.path == '/acquire-truncated' and last > 511:
                self.wfile.write(data[first:first+256*1024])
            elif self.path == '/wrong-format' or self.path == '/acquire-wrong-format' and last > 511:
                self.wfile.write(b'x'*(last-first+1))
            else:
                self.wfile.write(data[first:last+1])
        except (BrokenPipeError, ConnectionResetError):
            pass


if __name__ == '__main__':
    with http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            subprocess.run([sys.argv[1], f'http://127.0.0.1:{server.server_port}'], check=True, timeout=30)
            if len(sys.argv) > 2 and sys.argv[2] == '--operation':
                for path in ('/operation-ok?provider=private', '/operation-cancel',
                             '/operation-ready', '/operation-changed', '/operation-race',
                             '/runtime-ok', '/runtime-cancel', '/runtime-stop'):
                    assert [field for p, field in REQUESTS if p == path] == [
                        'bytes=0-511', f'bytes=0-{LENGTH-1}'], path
                assert len(REQUESTS) == 16, REQUESTS
                sys.exit(0)
            movie = [field for path, field in REQUESTS if path == '/movie?token=private']
            assert movie == ['bytes=0-511', 'bytes=17-2000000',
                             f'bytes={LENGTH-57}-{LENGTH-1}',
                             f'bytes=0-{LENGTH-1}', f'bytes=0-{LENGTH-1}'], movie
            for path in ('/webm', '/mkv'):
                assert [field for p, field in REQUESTS if p == path] == [
                    'bytes=0-511', 'bytes=0-31', f'bytes={LENGTH-57}-{LENGTH-1}']
            for path in ('/acquire', '/acquire-mkv', '/acquire-webm', '/acquire-cancel',
                         '/acquire-truncated', '/acquire-changed', '/acquire-wrong-format'):
                assert [field for p, field in REQUESTS if p == path] == [
                    'bytes=0-511', f'bytes=0-{LENGTH-1}'], path
        finally:
            server.shutdown()
            thread.join()
