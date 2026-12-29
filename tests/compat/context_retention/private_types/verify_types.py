"""Compare stream-loaded static type initialization across independent collectible contexts."""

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
CASES = (("Isolated", 255), ("Cached", 255), ("Transitive", 31),
         ("Save", 3), ("Reload", 15), ("Drop", 1), ("Isolated", 255))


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

    store = build("store", "TypeStore", "Store")
    access = build("access", "TypeAccess", "Access", f"-r:{store}")
    relay = build("relay", "TypeRelay", "Access", "-define:RELAY", f"-r:{access}")
    caller = build("caller", "PrivateTypes", "PrivateTypes", f"-resource:{store},Store.dll",
                   f"-resource:{relay},Relay.dll",
                   f"-resource:{access},Access.dll", exe=True)
    if set(caller.parent.glob("*.dll")) != {caller}:
        raise ValueError("unexpected adjacent DLL")
    cfg = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    wanted = ["\t".join([caller.stem, method, *(str(x ^ mask) for x in INPUTS)])
              for method, mask in (*CASES, ("Collect", 29))]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", dotnet, "--fx-version", FX, caller, tiered=tier)
        if rows != [FX, *wanted]:
            raise ValueError(f"unexpected reference, tier={tier}\n" + "\n".join(rows))
        print(f".NET {FX} tier={tier} passed {len(wanted) * len(INPUTS)} rows", flush=True)
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:-1]) + "\n", encoding="utf-8", newline="\n")
    (work / "collect.tsv").write_text(rows[-1] + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    return caller, cases, store, access


def reject_collection(work, native, caller):
    # The private caller is still suspended during the imported constructor.
    output = run(work, "collection", native, caller, work / "collect.tsv", expected_exit=1)
    errors = (work / "collection.err").read_text(encoding="utf-8").splitlines()
    expected = [f"PrivateTypes::Collect input={x} expected={x ^ 29} actual={-(2**31)} status=5" for x in INPUTS]
    if (output != [f"NovaCLR priority methods=1 rows={len(INPUTS)} exceptions=0"] or
            len(errors) != len(INPUTS) * 2 or errors[::2] != expected or
            any("imported initializer needs persistent reference storage [PrivateTypes.dll!PrivateTypes.Collect]"
                not in error for error in errors[1::2])):
        raise ValueError(f"unexpected collection result {output} {errors}")
    print("Nested collection refused before type initialization", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    caller, cases, store, access = prepare(work)
    native = args.native.resolve(strict=True)
    methods = [name for name, _ in CASES]
    for label, images in (("native", ()), ("registered", (store, access))):
        compare(work, label, native, caller, cases, methods, *images)
    reject_collection(work, native, caller)
