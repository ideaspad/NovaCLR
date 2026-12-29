"""Compare collectible context finalization with and without live reflection objects."""

import argparse
from pathlib import Path
import shutil
import tempfile
import zlib

from verify import FX, INPUTS, build, fingerprint, run

METHODS = ("DetachedName", "SavedAssembly", "SavedContexts", "ImplicitPeer",
           "ExplicitPeer", "Unobserved", "Observed", "Twice")


INHERITED = ("SelfCycle", "PeerCycle", "HeldAssembly", "HeldSnapshot", "HeldQuery", "HeldListener",
             "Explicit", "Mixed", "ReRegistered", "Declared", "DeclaredExplicit", "Alias")


def verify(work, native, inherited):
    project = "Inherited" if inherited else "Implicit"
    methods = INHERITED if inherited else METHODS
    for name, window in (("Raw", -15), ("GZip", 31), ("ZLib", 15)):
        encoder = zlib.compressobj(wbits=window)
        (work / f"{name}.bin").write_bytes(encoder.compress(b"Ox") + encoder.flush())
    payload = build(work, "original", "Catalog", "-p:Flavor=original", f"-p:Payload={work}")
    caller = build(work, "caller", project, f"-p:Original={payload}")
    if (caller.parent / "Catalog.dll").exists():
        raise ValueError("unexpected adjacent catalog")
    fingerprint(payload)
    fingerprint(caller)
    expected = ["\t".join([project, method, *(str(x ^ 15) for x in INPUTS)]) for method in methods]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, caller, tiered=tier)
        print(f"Microsoft .NET TieredCompilation={tier}", *rows, sep="\n", flush=True)
        if rows != [FX, *expected]:
            raise ValueError(f"unexpected reference observations with tier={tier}")
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    if native:
        fingerprint(native)
        actual = run(work, "native", native, caller, cases)
        wanted = [f"PASS {project}::{method} {len(INPUTS)}" for method in methods]
        wanted.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
        if actual != wanted:
            raise ValueError(f"unexpected native result {actual}")
        print(*actual, sep="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--inherited", action="store_true", help="test derived load contexts")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-implicit-"))
    try:
        verify(work, args.native.resolve(strict=True) if args.native else None, args.inherited)
    except BaseException:
        print("Retained inputs:", work)
        raise
    if not args.output:
        shutil.rmtree(work)
