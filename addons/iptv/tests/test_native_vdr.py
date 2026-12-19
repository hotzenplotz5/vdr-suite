# SPDX-License-Identifier: GPL-3.0-or-later
import re
import socket
import http.server
import socketserver
import subprocess
import sys
import threading

writes = []
missing = []
channels = [('C-1-2-3', 'Local:434000:C0:C:6900:0:0:0:0:3:1:2:0'),
            ('I-1-10000-1', 'Existing:10000:S=0|P=0|F=CURL:I:0:0:0:0:0:1:1:10000:0')]
original = list(channels)


class Vdr(socketserver.StreamRequestHandler):
    def reply(self, lines):
        for i, line in enumerate(lines):
            self.wfile.write(('250' + (' ' if i+1 == len(lines) else '-') + line + '\r\n').encode())

    def handle(self):
        self.wfile.write(b'220 fixture SVDRP VideoDiskRecorder 2.8.4\r\n')
        for raw in self.rfile:
            command = raw.decode().rstrip('\r\n')
            if command == 'LSTC :ids':
                self.reply([f'{i} {cid} {line}' for i, (cid, line) in enumerate(channels, 1)])
            elif command == 'PLUG iptv LIPT':
                if any(line.startswith('Wrong:') for cid, line in channels):
                    missing.append(True)
                self.reply([f'{i} {cid}:{line.split(":")[0]}:CURL'
                            for i, (cid, line) in enumerate(channels, 1)
                            if cid.startswith('I-') and (len(missing) > 2 or not line.startswith('Wrong:'))])
            else:
                writes.append(command)
                match = re.fullmatch(r'NEWC (News|Lost|Wrong|Mismatch|Real):(\d+):S=0\|P=0\|F=CURL\|'
                                     r'U=http%3A//127.0.0.1%3A[0-9]+/iptv/[a-f0-9]{32}/iptv_[a-f0-9]{32}'
                                     r'\|A=0:I:0:256=27:257=@15:0:0:1:1:\2:0', command)
                if not match:
                    self.wfile.write(b'501 unexpected\r\n')
                    return
                name, tid = match.groups()
                definition = command[5:]
                channels.append(('I-1-'+tid+'-1', definition.replace('256=27', '260=27')
                                 if name == 'Mismatch' else definition))
                if name == 'Lost':
                    return
                self.reply([f'{len(channels)} {definition}'])


def packet(pid, section):
    crc = 0xffffffff
    for byte in section:
        crc ^= byte << 24
        for _ in range(8):
            crc = ((crc << 1) ^ (0x04c11db7 if crc & 0x80000000 else 0)) & 0xffffffff
    return (bytes([0x47, 0x40 | (pid >> 8), pid & 255, 0x10, 0]) +
            section + crc.to_bytes(4, 'big')).ljust(188, b'\xff')


ts = (packet(0, bytes.fromhex('00 b00d 0001 c1 00 00 0001 f000')) +
      packet(4096, bytes.fromhex('02 b017 0001 c1 00 00 e100 f000 1b e100 f000 0f e101 f000'))) * 10


class Origin(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        assert self.path == '/private?token=fixture'
        self.send_response(200)
        self.end_headers()
        self.wfile.write(ts)


with socket.socket() as probe:
    probe.bind(('127.0.0.1', 0))
    relay_port = probe.getsockname()[1]
origin = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Origin)
threading.Thread(target=origin.serve_forever, daemon=True).start()
with socketserver.ThreadingTCPServer(('127.0.0.1', 0), Vdr) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        subprocess.run([sys.argv[1], str(server.server_address[1]), str(origin.server_port), str(relay_port)], timeout=30, check=True)
    finally:
        server.shutdown()
        origin.shutdown()
        origin.server_close()
assert channels[:2] == original
assert [line.split(':')[0] for line in writes] == ['NEWC News', 'NEWC Lost', 'NEWC Wrong', 'NEWC Mismatch', 'NEWC Real']
