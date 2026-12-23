#!/usr/bin/env python3
"""Serves the web build on this computer only and opens it in a browser.

Usage: serve_web.py [--dir DIR] [--port N] [--scene NAME] [--lan] [--online] [--no-open]

--lan lets other devices on the network open the page too, and prints the
link that joins a room hosted on this computer.

--online lets players sign in, as on the online page. The development service
accepts only http://localhost:8081, so add --port 8081.

The browser is told not to cache anything, so a rebuild never runs with an
older build's data file.
"""

import argparse
import functools
import http.server
import pathlib
import socket
import webbrowser

ROOT = pathlib.Path(__file__).resolve().parent.parent


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm", ".js": "text/javascript"}

    online = False

    def do_GET(self):
        if not self.online or self.path.split("?")[0] not in ("/", "/index.html"):
            return super().do_GET()
        page = (pathlib.Path(self.directory) / "index.html").read_bytes().replace(b"<html ", b"<html data-online ", 1)
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(page)))
        self.end_headers()
        self.wfile.write(page)

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_request(self, code="-", size="-"):
        if str(code) >= "400":
            super().log_request(code, size)


def lan_address():
    """This computer's address on its network. Sends nothing."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        try:
            probe.connect(("192.0.2.1", 9))
            return probe.getsockname()[0]
        except OSError:
            return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dir", type=pathlib.Path, default=ROOT / "build" / "web" / "site")
    parser.add_argument("--port", type=int, default=8090)
    parser.add_argument("--scene", default="")
    parser.add_argument("--lan", action="store_true", help="let other devices on the network open the page")
    parser.add_argument("--online", action="store_true", help="let players sign in")
    parser.add_argument("--no-open", action="store_true", help="only serve; open no browser")
    args = parser.parse_args()
    if not (args.dir / "index.html").is_file():
        parser.error(f"no web build in {args.dir}; run `pl build web` first")
    Handler.online = args.online
    handler = functools.partial(Handler, directory=str(args.dir))
    with http.server.ThreadingHTTPServer(("" if args.lan else "127.0.0.1", args.port), handler) as server:
        url = f"http://localhost:{args.port}/" + (f"?scene={args.scene}" if args.scene else "")
        print(f"{url}  (Ctrl+C stops)", flush=True)
        if args.lan and (address := lan_address()):
            print(f"on this network: http://{address}:{args.port}/", flush=True)
            print(f"to join a room hosted here: http://{address}:{args.port}/?join={address}&name=YOU", flush=True)
        if not args.no_open:
            webbrowser.open(url)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
