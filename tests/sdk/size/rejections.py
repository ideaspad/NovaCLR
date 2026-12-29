"""Replay a real BM-601 sample, then reject mutations in memory."""

import argparse
from copy import deepcopy
import json
from pathlib import Path

from measure import verify


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    actual = json.loads(parser.parse_args().report.read_text(encoding="utf-8"))
    verify(actual)
    changes = [
        (("plan", "backend"), "microsoft-dotnet"),
        (("plan", "compile"), []),
        (("environment", "toolchain"), {"VCToolsVersion": "unknown"}),
        (("external", 0), 0),
        (("external", 1), "a"*64),
        (("packages", "bcl", "pin"), "b"*64),
        (("packages", "bcl-aot", "base_manifest"), actual["packages"]["bcl"]["base_manifest"]+" "),
        (("packages", "bcl-aot", "sdk", "files", "base/lib/novaclr.lib", 1), "c"*64),
        (("stages", "empty", "raw", "archive", "files", "host.pdb", 0), 0),
        (("stages", "vm", "pair"), actual["stages"]["empty"]["pair"]),
        (("stages", "bcl", "stripped", "stdout"), []),
        (("stages", "app", "raw", "archive", "files", "Probe.dll", 1), "d"*64),
        (("stages", "aot", "raw", "stdout"), ["NOVACLR CORELIB PASS", "NOVACLR BCL PASS"]),
        (("stages", "aot", "stripped", "archive", "zip_bytes"), 0),
        (("stages", "aot", "stripped", "archive", "files", "Scalar.dll", 0), 42),
        (("stages", "aot", "stripped", "archive", "files", "System.Private.CoreLib.dll"),
         actual["external"]),
    ]
    for path, value in changes:
        altered = deepcopy(actual)
        parent = altered
        for key in path[:-1]:
            parent = parent[key]
        parent[path[-1]] = value
        try:
            verify(altered)
        except ValueError:
            continue
        raise AssertionError(f"accepted {path}")
    print(f"BM-601 {len(changes)} rejection controls OK")


if __name__ == "__main__":
    main()
