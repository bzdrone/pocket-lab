#!/usr/bin/env python3
"""Serves the web build on this computer only and opens it in a browser.

Usage: serve_web.py [--dir DIR] [--port N] [--scene NAME] [--no-open]

The browser is told not to cache anything, so a rebuild never runs with an
older build's data file.
"""

import argparse
import functools
import http.server
import pathlib
import webbrowser

ROOT = pathlib.Path(__file__).resolve().parent.parent


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm", ".js": "text/javascript"}

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_request(self, code="-", size="-"):
        if str(code) >= "400":
            super().log_request(code, size)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dir", type=pathlib.Path, default=ROOT / "build" / "web" / "site")
    parser.add_argument("--port", type=int, default=8090)
    parser.add_argument("--scene", default="")
    parser.add_argument("--no-open", action="store_true", help="only serve; open no browser")
    args = parser.parse_args()
    if not (args.dir / "index.html").is_file():
        parser.error(f"no web build in {args.dir}; run `pl build web` first")
    handler = functools.partial(Handler, directory=str(args.dir))
    with http.server.ThreadingHTTPServer(("127.0.0.1", args.port), handler) as server:
        url = f"http://localhost:{args.port}/" + (f"?scene={args.scene}" if args.scene else "")
        print(f"{url}  (Ctrl+C stops)", flush=True)
        if not args.no_open:
            webbrowser.open(url)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
