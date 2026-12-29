"""Replay two contract rejections and their recovery calls on NovaCLR hosts only."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess

from check_pair import check, require
from priority_wasm import INPUTS, build_clients
from wasm import Toolchain, digest


# Never start this DLL with a framework CLR. Consume only the two original
# files created by the reviewed contract_rejection fixture. No managed oracle.
PINS = {
    "ContractGuard.dll": "f155412c2b9f838912d6b778220b7c490e636d2f5c833500e9d58970b40f3ce6",
    "checks.tsv": "d2ec1b8b45c740432f94cccfca5dff87bdfd73631581f4a0d8cdaffcac5cee93",
}
SITES = (
    ("Empty", "06000001", "0013", "contract failure requires a managed listener and a valid kind"),
    ("Returning", "06000002", "0023", "terminal contract failures are not supported"),
)


def expected(table):
    rows, diagnostics = [], []
    for name, token, site, reason in SITES:
        rows.append("\t".join(("ContractGuard", name, *("0" for _ in INPUTS))))
        rows.append("\t".join(("ContractGuard", "Control", *(str(x ^ 1) for x in INPUTS))))
        for x in INPUTS:
            diagnostics.append(f"ContractGuard::{name} input={x} expected=0 actual=-2147483648 status=5")
            diagnostics.append(f"  invoke: 0x{token} IL_{site}: {reason} [ContractGuard.dll!ContractGuard.{name}]")
    require(table.read_text(encoding="ascii").splitlines() == rows, "rejection and recovery order")
    lines = ["PASS ContractGuard::Control 5"] * 2 + ["NovaCLR priority methods=4 rows=20 exceptions=0"]
    return lines, diagnostics


def verify(tools, install, wasm, pin, guard, out):
    check(wasm, install, pin)
    sources = {"ContractGuard.dll": guard / "bin/ContractGuard/release/ContractGuard.dll",
               "checks.tsv": guard / "checks.tsv"}
    require({n: digest(path) for n, path in sources.items()} == PINS, "reviewed contract guard")
    out.mkdir(parents=True)
    for name, source in sources.items():
        shutil.copyfile(source, out / name)
    require({n: digest(out / n) for n in PINS} == PINS, "copied contract guard")
    lines, errors = expected(out / "checks.tsv")
    hashes = build_clients(tools, install, wasm, out, PINS)
    for name in ("client.exe", "client.js", "client.wasm"):
        hashes[name] = digest(out / name)
    for backend, command in (("windows", [out / "client.exe"]), ("node", [tools.node, "client.js"])):
        require({n: digest(out / n) for n in PINS} == PINS, "unchanged contract guard")
        proc = subprocess.run([*command, "ContractGuard.dll", "checks.tsv"], cwd=out, env=tools.env,
                              stdin=subprocess.DEVNULL, timeout=120, capture_output=True)
        for suffix, content in (("txt", proc.stdout), ("err", proc.stderr)):
            log = out / (backend + "." + suffix)
            log.write_bytes(content)
            hashes[log.name] = digest(log)
        require(proc.returncode == 1 and proc.stdout.decode().splitlines() == lines
                and proc.stderr.decode().splitlines() == errors, backend + " rejection or recovery")
    check(wasm, install, pin)
    require({n: digest(path) for n, path in sources.items()} == PINS
            and all(digest(out / n) == h for n, h in hashes.items()), "changed guard artifacts")
    report = {"paired_summary_sha256": pin, "sha256": hashes, "subject": "NovaCLR C ABI only",
              "rejected": 10, "recovered": 10, "status": 5}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="ascii")
    print("Windows and Node each rejected 10 contract calls and recovered on 10 controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("install", "wasm", "packs", "guard", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    args = parser.parse_args()
    verify(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
           args.sha256.lower(), args.guard.resolve(), args.out.resolve())
