"""Run web-only count/final fixtures in a fresh local Chromium profile. See EVIDENCE.txt."""

import argparse
from contextlib import contextmanager
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import secrets
import subprocess
import tempfile
import threading
import time


HERE = Path(__file__).resolve().parent
PASS = [
    "verified call 06000001 IL_0002 -> 06000002 via Frame::call",
    "verified call 06000002 IL_0004 -> 06000003 via Frame::call",
    "AOT wasm32-emscripten PASS: 8 routes, exceptions, budgets, fallback, loop",
]


@contextmanager
def serve(js, wasm, page=None, hold=90, *, report_limit=65536):
    if type(report_limit) is not int or not 0 < report_limit <= 256 * 1024:
        raise ValueError("invalid local report limit")
    prefix = "/" + secrets.token_urlsafe(24) + "/"
    assets = {
        prefix: ("text/html; charset=utf-8", (HERE / "index.html").read_bytes() if page is None else page),
        prefix + "bundle.js": ("text/javascript", js),
        prefix + "bundle.wasm": ("application/wasm", wasm),
    }
    finished = threading.Event()
    received = []
    hits = []

    class LocalHandler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def reply(self, mime, data):
            self.send_response(200)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            if self.headers.get("Host") != host:
                self.send_error(403)
            elif self.path in assets:
                hits.append(self.path)
                self.reply(*assets[self.path])
            elif self.path == prefix + "hold":
                finished.wait(hold)
                self.reply("image/gif", b"")
            else:
                self.send_error(404)

        def do_POST(self):
            if (self.path != prefix + "report" or self.headers.get("Host") != host or
                    self.headers.get("Origin") != origin):
                self.send_error(403)
                return
            size = self.headers.get("Content-Length", "")
            if not size.isdecimal() or not 0 < int(size) <= report_limit:
                self.send_error(400)
                return
            received.append(json.loads(self.rfile.read(int(size))))
            self.reply("text/plain", b"OK")
            finished.set()

    with ThreadingHTTPServer(("127.0.0.1", 0), LocalHandler) as server:
        host = f"127.0.0.1:{server.server_port}"
        origin = f"http://{host}"
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            yield origin + prefix, received, finished
        finally:
            finished.set()
            server.shutdown()
            worker.join()
    if sorted(hits) != sorted(assets):
        names = [path.removeprefix(prefix) or "index" for path in hits]
        raise RuntimeError(f"incomplete or repeated page/JS/Wasm download: {names}")


def validate(report, wasm):
    if report.get("sha256") != hashlib.sha256(wasm).hexdigest() or report.get("length") != len(wasm):
        raise RuntimeError(f"unexpected web module or startup failure: {report}")
    if "Chrome/" not in report.get("userAgent", ""):
        raise RuntimeError("expected a browser result")
    first, missing, empty, recovered = report["runs"]
    for run in (first, recovered):
        if run["status"] != 0 or run["exit"] != 0 or run["out"] != PASS or run["err"]:
            raise RuntimeError(f"unexpected success run: {run}")
    for run, message in ((missing, "input: cannot open DLL"),
                         (empty, "metadata: empty image input")):
        if run["status"] != 1 or run["exit"] != 1 or run["out"] or run["err"] != [message]:
            raise RuntimeError(f"expected {message!r}, got {run}")


@contextmanager
def isolated_profile():
    directory = tempfile.TemporaryDirectory(prefix="nova-web-profile-")
    try:
        yield directory.name
    finally:
        # A launcher can exit before Chromium's profile lock is released.
        deadline = time.monotonic() + 20
        while True:
            try:
                directory.cleanup()
                break
            except PermissionError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.25)


def collect(browser, js, wasm, page=None, hold=90):
    with isolated_profile() as profile:
        with serve(js, wasm, page, hold) as (address, received, finished):
            flags = ["--headless=new", "--dump-dom", "--no-first-run", "--no-default-browser-check",
                     "--disable-background-networking", "--disable-extensions", "--disable-sync",
                     "--disable-component-update", "--disable-default-apps", "--disable-gpu",
                     f"--user-data-dir={profile}"]
            process = subprocess.run(
                [browser, *flags, address], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                timeout=hold + 30, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            if process.returncode == 0:
                finished.wait(75)
            if not received:
                print(f"{browser.name} exit={process.returncode}, no report", flush=True)
        if process.returncode != 0 or len(received) != 1:
            raise RuntimeError(f"{browser.name} exit {process.returncode}, reports {len(received)}")
    return received[0]


def run(browser, out, mode):
    js = (out / (mode + ".js")).read_bytes()
    wasm = (out / (mode + ".wasm")).read_bytes()
    record = collect(browser, js, wasm)
    validate(record, wasm)
    record.update(browser=browser.name, mode=mode, jsBytes=len(js),
                  jsSha256=hashlib.sha256(js).hexdigest())
    print(json.dumps(record, ensure_ascii=False), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("browser", type=Path, help="Installed Chromium browser executable")
    parser.add_argument("out", type=Path, help="Directory produced by build.py")
    parser.add_argument("--mode", choices=["count", "final", "both"], default="both")
    args = parser.parse_args()
    for variant in (("count", "final") if args.mode == "both" else [args.mode]):
        run(args.browser.resolve(strict=True), args.out.resolve(strict=True), variant)
