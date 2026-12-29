"""Check native integer operators against Microsoft x64 and x86 reference executions."""

import argparse
import json
from pathlib import Path
import runpy
import shutil

from check_pair import check, require
from priority_wasm import INPUTS, SOURCE, X86_HOST, replay_pair
from wasm import Toolchain, digest, run


def references(out, x86):
    require(digest(x86) == X86_HOST, "expected Microsoft .NET 10.0.14 win-x86 host")
    driver = runpy.run_path(str(SOURCE / "native_ops/verify.py"))
    driver["verify"](out, None)
    narrow = out / "x86"
    narrow.mkdir()
    result = run(narrow, None, x86, "--fx-version", "10.0.14", out / "bin/Oracle/release/Oracle.dll")
    require(result.decode().split() == ["10.0.14", "18"], "x86 operator count")
    for name in ("NativeOps.dll", "sites.tsv"):
        require(digest(out / name) == digest(narrow / name), name + " differs by architecture")
    shutil.copyfile(narrow / "cases.tsv", out / "x86.tsv")


def expected(out):
    def read(name):
        rows = {}
        for row in (out / name).read_text(encoding="utf-8").splitlines():
            owner, method, *cells = row.split("\t")
            require(owner == "NativeOps" and method not in rows and len(cells) == len(INPUTS), row)
            rows[method] = list(map(int, cells))
        return rows

    wide, narrow = read("cases.tsv"), read("x86.tsv")
    require(list(wide) == list(narrow) and len(wide) == 18, "native operator order")
    # Signed native logical shift differs for negative operands. Narrowing after
    # conv.i/conv.u differs for nonzero values shifted left by 32 bits.
    errors = []
    for method in wide:
        for x, a, b in zip(INPUTS, wide[method], narrow[method]):
            shifted = method in ("From32", "From64") and x < 0
            overflow = method in ("NarrowOverflow", "UNarrowOverflow") and x != 0
            require((a != b) == (shifted or overflow), "unexpected width effect " + method)
            if a != b:
                errors.append(f"NativeOps::{method} input={x} expected={a} actual={b} status=0")
    require(len(errors) == 12, "unexpected differential count")
    lines = [f"PASS NativeOps::{name} {len(INPUTS)}" for name in wide]
    return lines + ["NovaCLR priority methods=18 rows=90 exceptions=0"], errors


def compare(tools, install, wasm, pin, out, x86):
    check(wasm, install, pin)
    out.mkdir(parents=True)
    references(out, x86)
    lines, errors = expected(out)
    hashes = replay_pair(tools, install, wasm, out, ("NativeOps.dll", "cases.tsv", "x86.tsv"),
                         lines, errors, "x86.tsv")
    check(wasm, install, pin)
    report = {"paired_summary_sha256": pin, "methods": 18, "rows": 90, "x86_host_sha256": X86_HOST,
              "windows_vs_windows": "matched", "wasm_vs_windows_differences": errors,
              "wasm_vs_x86": "matched", "sha256": hashes}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8")
    print(lines[-1], "Windows matched, Wasm raw differences", len(errors), "Wasm x86 matched")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("install", "wasm", "packs", "out", "dotnet-x86"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="Previously saved SHA-256 of wasm/summary.json")
    args = parser.parse_args()
    compare(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
            args.sha256.lower(), args.out.resolve(), args.dotnet_x86.resolve(strict=True))
