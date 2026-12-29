"""Compare initialization and failure isolation across collectible stream loads."""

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
PLAIN = (("Success", 15), ("ModuleFault", 127), ("TypeFault", 127),
         ("Hold", 3), ("Recall", 15), ("Drop", 1), ("Success", 15), ("Binding", 15))
CASES = (*PLAIN, ("Reflection", 31))


def reference(work):
    work.mkdir(parents=True, exist_ok=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    refs = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO")

    def compile_file(name, target, *options):
        target.parent.mkdir(parents=True, exist_ok=True)
        run(work, name, dotnet, csc, "-noconfig", "-nologo", "-nostdlib+", "-langversion:14",
            "-optimize+", "-deterministic+", "-warnaserror+", f"-out:{target}", *options,
            *(f"-r:{pack / (ref + '.dll')}" for ref in refs), HERE / (name + ".cs"))
        fingerprint(target)

    worker = work / "payload/PrivateWorker.dll"
    caller = work / "Loader.dll"
    compile_file("PrivateWorker", worker, "-target:library")
    compile_file("Loader", caller, "-target:exe", f"-resource:{worker},Worker.dll")
    if set(work.glob("*.dll")) != {caller}:
        raise ValueError("private worker must only be available as an embedded stream")
    cfg = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    wanted = ["\t".join(["Loader", method, *(str(x ^ mask) for x in INPUTS)]) for method, mask in CASES]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", dotnet, "--fx-version", FX, caller, tiered=tier)
        if rows != [FX, *wanted]:
            raise ValueError(f"unexpected .NET result for tier={tier}\n" + "\n".join(rows))
        print(f".NET {FX} tier={tier} passed {len(CASES) * len(INPUTS)} rows", flush=True)
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    plain = work / "plain.tsv"
    plain.write_text("\n".join(rows[1:1 + len(PLAIN)]) + "\n", encoding="utf-8", newline="\n")
    return caller, cases, plain, dotnet.parent / "shared/Microsoft.NETCore.App" / FX


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--budget", required=True, type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    caller, cases, plain, shared = reference(output)
    native = args.native.resolve(strict=True)
    compare(output, "native", native, caller, plain, [name for name, _ in PLAIN])
    compare(output, "framework", native, caller, cases, [name for name, _ in CASES],
            shared / "System.Runtime.dll", shared / "System.Private.CoreLib.dll")
    result = run(output, "budget", args.budget.resolve(strict=True), "--initializers", caller)
    if result != ["Private initializer limits, retry and release OK"]:
        raise ValueError(f"unexpected budget output {result}")
    print(result[0], flush=True)
