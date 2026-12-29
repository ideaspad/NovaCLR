"""Verify the 17 mixed declaration migrations on plain and instrumented x64 hosts.

Run from a Developer PowerShell with --hosts BIN --runtime FX --out NEW.
Use the same Release build for the public hosts and the signature test.
The CopyTo check remains a native exception regression.
"""
import argparse
from pathlib import Path
import sys

from decimal_cases import IMAGES, digest
from migration import require
from phase3 import HERE, run


def verify(hosts, runtime, out):
    tools = ("priority_plain", "bcl_audit_host", "bcl_core_signature")
    paths = [runtime / name for name in IMAGES] + [hosts / (tool + ".exe") for tool in tools]
    hashes = {p: digest(p) for p in paths}
    require(all(hashes[runtime / name] == sha for name, sha in IMAGES.items()), "wrong framework images")
    out.mkdir(parents=True)
    (out / "inputs.sha256").write_text(
        "".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii", newline="\n")
    run(out, "signature", hosts / "bcl_core_signature.exe", runtime / "System.Private.CoreLib.dll")
    for group in ("bigmul", "float", "minmax", "copy_to"):
        flags = () if group == "copy_to" else ("--phase", "removed")
        run(out, group, sys.executable, "-B", HERE / f"{group}_cases.py",
            "--hosts", hosts, "--runtime", runtime, "--out", out / group, *flags)
    require(all(digest(p) == h for p, h in hashes.items()), "verification inputs changed")
    print("PASS 17 original roots, signed aliases, missing dependencies and CopyTo diagnostics")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, required=True, type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
