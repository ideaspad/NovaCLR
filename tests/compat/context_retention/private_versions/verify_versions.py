"""Compare stream-loaded dependencies across independent collectible contexts."""

import argparse
import json
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from generations import compare
from verify import FX, INPUTS, fingerprint, run
sys.path.pop(0)

SDK = "10.0.403"
CASES = (("Exact", 7), ("Isolated", 31), ("Lower", 7), ("Retry", 31),
         ("ExactRetry", 7), ("Metadata", 15), ("Save", 3), ("Recall", 7), ("Drop", 1))


def prepare(work):
    work.mkdir(parents=True, exist_ok=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    refs = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO")

    def build(folder, name, source, *options, exe=False):
        target = work / folder / (name + ".dll")
        target.parent.mkdir(parents=True, exist_ok=True)
        run(work, folder, dotnet, csc, "-noconfig", "-nologo", "-nostdlib+", "-langversion:14",
            "-optimize+", "-deterministic+", "-warnaserror+", "-target:exe" if exe else "-target:library",
            *(f"-r:{pack / (ref + '.dll')}" for ref in refs), f"-out:{target}", *options, HERE / (source + ".cs"))
        fingerprint(target)
        return target

    old = build("old", "VersionLeaf", "VersionLeaf")
    new = build("new", "VersionLeaf", "VersionLeaf", "-define:NEWER")
    middle = build("middle", "VersionMiddle", "VersionRelay", "-define:MIDDLE", f"-r:{old}")
    relay = build("relay", "VersionRelay", "VersionRelay", f"-r:{old}", f"-r:{middle}")
    strict = build("strict", "VersionStrict", "VersionRelay", f"-r:{new}", f"-r:{middle}")
    caller = build("caller", "VersionLoader", "VersionLoader", f"-resource:{old},Old.dll",
                   f"-resource:{new},New.dll", f"-resource:{middle},Middle.dll",
                   f"-resource:{relay},Relay.dll", f"-resource:{strict},Strict.dll", exe=True)
    if set(caller.parent.glob("*.dll")) != {caller} or old.read_bytes() == new.read_bytes():
        raise ValueError("unexpected adjacent or identical fixtures")
    cfg = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    wanted = ["\t".join([caller.stem, method, *(str(x ^ mask) for x in INPUTS)]) for method, mask in CASES]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", dotnet, "--fx-version", FX, caller, tiered=tier)
        if rows != [FX, *wanted]:
            raise ValueError(f"unexpected reference, tier={tier}\n" + "\n".join(rows))
        print(f".NET {FX} tier={tier} passed {len(CASES) * len(INPUTS)} rows", flush=True)
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    return caller, cases, old, new, relay


def host_version(work, native, old, new, relay):
    # Explicit ABI registrations retain their original exact-version policy.
    path = work / "host.tsv"
    row = "\t".join(["Relay", "Run", *(str(x ^ 19) for x in INPUTS)])
    path.write_text(row + "\n", encoding="utf-8", newline="\n")
    summary = f"NovaCLR priority methods=1 rows={len(INPUTS)} exceptions=0"
    success = run(work, "exact", native, "--load", new, "--load", old, relay, path)
    if success != [f"PASS Relay::Run {len(INPUTS)}", summary]:
        raise ValueError(f"unexpected host target {success}")
    refused = run(work, "wrong", native, "--load", new, relay, path, expected_exit=1)
    errors = (work / "wrong.err").read_text(encoding="utf-8").splitlines()
    expected = [f"Relay::Run input={x} expected={x ^ 19} actual={-(2**31)} status=5" for x in INPUTS]
    if (refused != [summary] or errors[::2] != expected or len(errors) != 2 * len(INPUTS) or
            any("unresolved linked MemberRef [VersionRelay.dll!Relay.Run]" not in e for e in errors[1::2])):
        raise ValueError(f"unexpected host refusal {refused} {errors}")
    print("Explicit registration accepted the exact version and refused the mismatched version", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    caller, cases, old, new, relay = prepare(work)
    native = args.native.resolve(strict=True)
    methods = [name for name, _ in CASES]
    for label, images in (("native", ()), ("registered", (old, new)), ("reversed", (new, old))):
        compare(work, label, native, caller, cases, methods, *images)
    host_version(work, native, old, new, relay)
