"""Compare stream-loaded module cycles across independent collectible contexts."""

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
CASES = (("Isolated", 31), ("ModuleFault", 63), ("CallFault", 63), ("Field", 31),
         ("Save", 3), ("Recall", 7), ("Drop", 1),
         ("SaveFailure", 3), ("RecallFailure", 15), ("Drop", 1), ("Isolated", 31))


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

    stub = build("stub", "GraphHead", "Graph", "-define:STUB")
    tail = build("tail", "GraphTail", "Graph", f"-r:{stub}")
    bridge = build("bridge", "GraphBridge", "Graph", "-define:BRIDGE", f"-r:{tail}")
    head = build("head", "GraphHead", "Graph", "-define:HEAD", f"-r:{bridge}")
    module = build("module", "GraphTail", "Graph", "-define:MODULE_FAULT", f"-r:{head}")
    call = build("call", "GraphTail", "Graph", "-define:CALL_FAULT", f"-r:{head}")
    collect = build("collect", "GraphTail", "Graph", "-define:DENIED", f"-r:{head}")
    reader = build("reader", "GraphReader", "Graph", "-define:READER", f"-r:{tail}")
    caller = build("caller", "PrivateChain", "PrivateChain", f"-resource:{head},Head.dll",
                   f"-resource:{reader},Reader.dll",
                   f"-resource:{collect},Collect.dll",
                   f"-resource:{bridge},Bridge.dll", f"-resource:{tail},Tail.dll",
                   f"-resource:{module},ModuleFault.dll", f"-resource:{call},CallFault.dll", exe=True)
    tails = {p.read_bytes() for p in (tail, module, call, collect)}
    if set(caller.parent.glob("*.dll")) != {caller} or len(tails) != 4:
        raise ValueError("unexpected adjacent or identical fixtures")
    cfg = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    wanted = ["\t".join([caller.stem, method, *(str(x ^ mask) for x in INPUTS)])
              for method, mask in (*CASES, ("Collect", 1242001))]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", dotnet, "--fx-version", FX, caller, tiered=tier)
        if rows != [FX, *wanted]:
            raise ValueError(f"unexpected reference, tier={tier}\n" + "\n".join(rows))
        print(f".NET {FX} tier={tier} passed {len(wanted) * len(INPUTS)} rows", flush=True)
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:-1]) + "\n", encoding="utf-8", newline="\n")
    (work / "collect.tsv").write_text(rows[-1] + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    return caller, cases, head, bridge, module


def reject_collection(work, native, caller):
    # CoreCLR has a complete root set here. The private caller is suspended
    # in NovaCLR, so a nested module requiring a collection must be refused.
    output = run(work, "collect-refusal", native, caller, work / "collect.tsv", expected_exit=1)
    errors = (work / "collect-refusal.err").read_text(encoding="utf-8").splitlines()
    expected = [f"PrivateChain::Collect input={x} expected={x ^ 1242001} actual={-(2**31)} status=5"
                for x in INPUTS]
    if (output != [f"NovaCLR priority methods=1 rows={len(INPUTS)} exceptions=0"] or
            len(errors) != len(INPUTS) * 2 or errors[::2] != expected or
            any("imported initializer needs persistent reference storage [PrivateChain.dll!PrivateChain.Bind]" not in e
                for e in errors[1::2])):
        raise ValueError(f"unexpected collection result {output} {errors}")
    print("Nested collection refused before module execution", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    caller, cases, head, bridge, module = prepare(work)
    native = args.native.resolve(strict=True)
    methods = [name for name, _ in CASES]
    for label, images in (("native", ()), ("registered", (head, bridge, module))):
        compare(work, label, native, caller, cases, methods, *images)
    reject_collection(work, native, caller)
