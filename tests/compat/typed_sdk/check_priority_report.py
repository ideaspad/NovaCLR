"""Check exact byte limits on the local priority and default browser report paths."""

from http.client import HTTPConnection
import json
import runpy
from urllib.parse import urlsplit

from check_pair import require
from priority_browser import SERVER


def check(serve, limit, **options):
    assets = {"": b"test", "bundle.js": b"script", "bundle.wasm": b"module"}
    with serve(assets["bundle.js"], assets["bundle.wasm"], assets[""], **options) as session:
        address, reports, done = session
        url = urlsplit(address)
        require(url.hostname == "127.0.0.1", "loopback")

        def request(name, body=None):
            client = HTTPConnection(url.hostname, url.port, timeout=15)
            try:
                client.request("GET" if body is None else "POST", url.path + name, body,
                               {"Origin": "http://" + url.netloc, "Content-Type": "application/json"})
                response = client.getresponse()
                return response.status, response.read()
            finally:
                client.close()

        for name, data in assets.items():
            require(request(name) == (200, data), name)
        for size in (0, limit + 1):
            body = b"" if not size else b'"' + b'x' * (size - 2) + b'"'
            require(request("report", body)[0] == 400 and not reports and not done.is_set(),
                    "oversized or empty report")
        body = b'{"err":["' + b'x' * (limit - len(b'{"err":[""]}')) + b'"]}'
        require(len(body) == limit and request("report", body) == (200, b"OK"), "exact limit")
        require(done.wait(5) and reports == [json.loads(body)], "intact report")


if __name__ == "__main__":
    server = runpy.run_path(str(SERVER))["serve"]
    check(server, 65536)
    check(server, 256 * 1024, report_limit=256 * 1024)
    for value in (0, -1, 256 * 1024 + 1, True, "65536"):
        try:
            with server(b"", b"", b"", report_limit=value):
                raise AssertionError("invalid report limit accepted")
        except ValueError:
            continue
        raise AssertionError("invalid report limit accepted")
    print("Local reports accepted at 64 and 256 KiB, rejected 4 invalid bodies and 5 invalid limits")
