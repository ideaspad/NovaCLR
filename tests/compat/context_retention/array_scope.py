"""Verify cross-image static array identity and loader lifetimes with .NET 10."""

import argparse
from pathlib import Path
import re
import shutil
import tempfile

from verify import FX, build, fingerprint, run


def exercise(work, caller, peer, native):
    for path in (caller, peer):
        fingerprint(path)
    if set(caller.parent.glob("*.dll")) != {caller}:
        raise ValueError("the private peer must only be embedded in the caller")
    rows = run(work, "reference", "dotnet", "--fx-version", FX, caller)
    if rows != [FX] + ["15"] * 27:
        raise ValueError(f"unexpected private array identities or unload results {rows}")
    print("Microsoft .NET", *rows, flush=True)
    if not native:
        return
    locations = [match[1] for row in run(work, "runtimes", "dotnet", "--list-runtimes")
                 if (match := re.fullmatch(r"Microsoft\.NETCore\.App " + re.escape(FX) + r" \[(.+)\]", row))]
    if len(locations) != 1:
        raise ValueError(f"expected one Microsoft.NETCore.App {FX} runtime")
    runtime = Path(locations[0]) / FX
    facade = runtime / "System.Runtime.dll"
    core = runtime / "System.Private.CoreLib.dll"
    for path in (native, facade, core):
        fingerprint(path)
    rows = run(work, "scope", native, caller, peer, facade, core)
    if not rows or rows[-1] != "Verified shared arrays and fresh host generations":
        raise ValueError(f"invalid ownership checks {rows}")
    print(*rows, sep="\n", flush=True)


def verify(work, native):
    peer = build(work, "peer", "ArrayPeer")
    caller = build(work, "entry", "ArrayScope", f"-p:Peer={peer}")
    exercise(work, caller, peer, native)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="novaclr-array-scope-"))
    work.mkdir(parents=True, exist_ok=True)
    try:
        verify(work, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)
