#!/usr/bin/env python3
"""Lets a friend elsewhere be player 2 without opening the whole Link to the internet.

Serves on localhost:8790 only the Link's /p2 page and POST /api/p2 (everything else: 404), so a tunnel can point
at it: `cloudflared tunnel --url http://localhost:8790` prints a https://….trycloudflare.com address to send the
friend. The Link's page has no password: never tunnel the Link itself.

    python3 tools/p2_gate.py [link address, default 192.168.31.187]
"""
import sys
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

LINK = "http://" + (sys.argv[1] if len(sys.argv) > 1 else "192.168.31.187")


class Gate(BaseHTTPRequestHandler):
    def relay(self, method):
        path = self.path.split("?")[0]
        if (method, path) not in (("GET", "/p2"), ("GET", "/"), ("POST", "/api/p2")):
            return self.send_error(404)
        if path == "/":
            self.path = "/p2"
        try:
            with urllib.request.urlopen(urllib.request.Request(LINK + self.path, method=method, data=b"" if method == "POST" else None), timeout=5) as r:
                body, code, kind = r.read(), r.status, r.headers.get("Content-Type", "text/plain")
        except urllib.error.HTTPError as e:
            body, code, kind = e.read(), e.code, "text/plain"
        except OSError:
            body, code, kind = b"the Link does not answer", 502, "text/plain"
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.relay("GET")

    def do_POST(self):
        self.relay("POST")

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    print(f"player 2 gate: http://localhost:8790 -> {LINK}/p2 and /api/p2 only")
    ThreadingHTTPServer(("127.0.0.1", 8790), Gate).serve_forever()
