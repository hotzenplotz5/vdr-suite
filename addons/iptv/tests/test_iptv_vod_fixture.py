# SPDX-License-Identifier: GPL-3.0-or-later
"""Loopback Xtream VOD replies for test_iptv_vod_catalog."""
import http.server
import json
import subprocess
import sys
import threading
import urllib.parse

MOVIE = {"stream_id": "5", "name": "DE - Film (2020)", "category_id": "1", "rating": "7.5",
         "container_extension": "mkv", "plot": "Text", "direct_source": "http://evil.invalid/x"}
SERIES = {"series_id": 9, "name": "Serie", "category_id": 1, "releaseDate": "2011-04-17", "rating": ""}
ONE = {"id": "101", "episode_num": 1, "title": "Eins", "season": 1, "info": []}
TWO = {"id": 201, "episode_num": "1", "title": "Zwei", "season": 2, "info": {"plot": "x"}}


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        case = parsed.path.split("/")[1]
        query = urllib.parse.parse_qs(parsed.query)
        action = query["action"][0]
        if action.endswith("_categories"):
            data = [{"category_id": "1", "category_name": "Kino"}]
        elif action == "get_vod_streams":
            data = [MOVIE, {"stream_id": 6, "name": ""}]
            if case == "duplicate":
                data.append(MOVIE)
        elif action == "get_series":
            data = [SERIES]
        else:
            assert query["series_id"] == ["9"]
            two = dict(TWO, id=101) if case == "duplicate" else TWO
            data = {"info": {}, "episodes": [[ONE], [two]] if case == "arrays"
                    else {"1": [ONE], "2": [two]}}
        body = json.dumps(data).encode()
        if case == "broken":
            body = body[:-1]
        self.send_response(200)
        self.end_headers()
        self.wfile.write(body)


with http.server.HTTPServer(("127.0.0.1", 0), Handler) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        subprocess.run([sys.argv[1], f"http://127.0.0.1:{server.server_port}"], check=True, timeout=30)
    finally:
        server.shutdown()
