"""Run char_hex_recovery.exe using the caller and oracle from char_cases.py --phase removed."""
import argparse
from pathlib import Path
import subprocess

from char_cases import HEX
from migration import require
from scalar_cases import framework


def verify(host, runtime, out):
    facade, core = framework(runtime)
    caller = out / "caller/bin/Release/net10.0/CharClient.dll"
    bridge = out / "bridge/bin/Release/net10.0/CharBridge.dll"
    sites = {}
    for line in (out / "sites.tsv").read_text(encoding="ascii").splitlines():
        name, method, il, *_ = line.split("\t")
        if name.startswith(("Direct_", "Foreign_")):
            require(name not in sites, "duplicate char call site")
            sites[name] = [method, il]
    rows = {}
    for line in (out / "oracle.tsv").read_text(encoding="ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == 5, "wrong char entry")
        rows[name] = "".join(values)
    records = []
    for mode in ("Direct", "Foreign"):
        for op in HEX:
            for start in range(0, 40, 5):
                name = f"{mode}_{op}_{start}"
                records.extend([name, *sites[name], rows[name]])
    subprocess.run([host, caller, facade, core, bridge, *records], timeout=180, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("host", "runtime", "cases"):
        parser.add_argument("--" + flag, type=Path, required=True)
    args = parser.parse_args()
    verify(args.host.resolve(), args.runtime.resolve(), args.cases.resolve())
