"""Drive the isolated ordinary and traced predicate-bit runners on an independent .NET oracle."""
import argparse
from pathlib import Path
import subprocess
import time

from decimal_cases import digest
from migration import require
from scalar_cases import framework
from wrapped_predicates import INTEROP

ORACLE = "dca31971b4ff4a09c60ebf1fe856c5e7c2e174547873e051165467a164e38e67"


def run(work, fx, mode, out):
    out.mkdir(parents=True)
    dll, masks = work / "PredicateBits.dll", work / "PredicateBits.out"
    require(digest(masks) == ORACLE and masks.stat().st_size == 4 * (65536 + 196656), "wrong reference bits")
    base = "predicate_bits"
    if mode == "grouped":
        base = "predicate_grouped"
        dll, masks = work / "GroupedBits.dll", work / "GroupedBits.out"
        require(masks.read_bytes() == bytes(2049 * 4), "wrong grouped reference bits")
    interop = fx / "System.Runtime.InteropServices.dll"
    require(digest(interop) == INTEROP, "wrong interop facade")
    files = framework(fx)
    jobs = []
    for stage, folder in (("old", "old"), ("new", "removed")):
        for label, extra in (("fixed", []), ("facade", [interop])):
            for suffix in ("", "_audit"):
                exe = work / folder / (base + suffix + ".exe")
                jobs.append((stage + "-" + label + suffix, [exe, mode, stage, dll, masks, *files, *extra]))
    if mode == "grouped":
        jobs.reverse()
    inputs = {p: digest(p) for _, cmd in jobs for p in cmd if isinstance(p, Path)}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in inputs.items()), encoding="utf8")
    for label, cmd in jobs:
        start = time.monotonic()
        run = subprocess.run(cmd, capture_output=True, timeout=1800)
        (out / (label + ".log")).write_bytes(run.stdout + run.stderr)
        print(label, f"{time.monotonic() - start:.1f}s", (run.stdout + run.stderr).decode().strip(), flush=True)
        require(not run.returncode and not run.stderr, label + " failed")
        results = [row for row in run.stdout.splitlines() if row.startswith(b"PASS")]
        require(len(results) == 2, label + " wrong result inventory")
        if mode != "sample":
            require(results == [b"PASS HalfFlags rows=65536", b"PASS NativeFlags rows=196656"],
                    label + " incomplete sweep")
    require(all(digest(p) == h for p, h in inputs.items()), "changed test images")
    print("PASS", mode, "predicate-bit sweep", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", choices=["sample", "full", "grouped"], default="grouped")
    for name in ("work", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    run(args.work, args.runtime, args.mode, args.out)
