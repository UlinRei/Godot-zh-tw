#!/usr/bin/env python3
"""本機測試網頁匯出用的靜態伺服器，補上多執行緒版需要的 COOP／COEP 標頭。

用法：python serve_web.py <資料夾> [--port 8060] [--coep require-corp|credentialless]
"""
import argparse, functools, http.server


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm", ".js": "text/javascript"}
    coep = "require-corp"

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", self.coep)
        self.send_header("Cross-Origin-Resource-Policy", "same-origin")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


parser = argparse.ArgumentParser()
parser.add_argument("directory")
parser.add_argument("--port", type=int, default=8060)
parser.add_argument("--coep", choices=["require-corp", "credentialless"], default="require-corp")
args = parser.parse_args()
Handler.coep = args.coep
server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), functools.partial(Handler, directory=args.directory))
print(f"http://127.0.0.1:{args.port}/  (COEP: {args.coep})", flush=True)
try:
    server.serve_forever()
except KeyboardInterrupt:
    pass
