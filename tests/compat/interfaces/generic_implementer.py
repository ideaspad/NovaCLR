"""Compare closed generic struct implementers and per-instantiation static storage."""
import argparse
import json
from pathlib import Path
import tempfile

from inherited_operators import CORE, DOTNET, FACADE, INPUTS, run

HERE = Path(__file__).resolve().parent
METHODS = ("Immediate", "PropertyOnly", "Through", "Wide", "Independent", "Initial", "Declared", "Both", "Local")


def generate(folder):
    folder.mkdir(parents=True)
    compiler = DOTNET.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    common = [DOTNET, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
              "-deterministic+", "-optimize+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    source = HERE / "generic_implementer.cs.in"
    run(folder, "store", [*common, "-target:library", "-out:Store.dll", "-define:CONTRACT", source])
    run(folder, "client", [*common, "-r:Store.dll", "-out:Client.dll", source])
    runtime = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (folder / "Client.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")
    run(folder, "reference", [DOTNET, "Client.dll"])


def verify(folder, native):
    rows = {}
    for name, line in zip(METHODS, (folder / "reference.log").read_text().splitlines(), strict=True):
        owner, method, *values = line.split("\t")
        if (owner != "Client" or method != name or len(values) != len(INPUTS) or
                any(not -(2**31) <= int(value) < 2**31 for value in values)):
            raise ValueError(f"Unexpected reference {line}")
        rows[method] = line
    if native:
        expected = [f"PASS Client::{method} {len(INPUTS)}" for method in METHODS]
        count = len(METHODS) * len(INPUTS)
        expected.append(f"NovaCLR priority methods={len(METHODS)} rows={count} exceptions=0")
        args = [native, "--load", CORE, "--load", FACADE, "--load", folder / "Store.dll",
                folder / "Client.dll", folder / "reference.log"]
        if run(folder, native.stem, args) != (expected, []):
            raise ValueError("Different generic implementer results")
        table = folder / "missing.tsv"
        table.write_text(rows["Declared"] + "\n" + rows["Local"] + "\n", encoding="utf-8", newline="\n")
        args = [native, "--load", CORE, "--load", FACADE, folder / "Client.dll", table]
        output, errors = run(folder, "missing", args, expected=1)
        if (output != ["PASS Client::Local 5", "NovaCLR priority methods=2 rows=10 exceptions=0"] or
                len(errors) != 2 * len(INPUTS)):
            raise ValueError("Missing assembly rejection or recovery")
        for i, value in enumerate(INPUTS):
            message, trace = errors[2 * i:2 * i + 2]
            if (not message.startswith(f"Client::Declared input={value} ") or not message.endswith("status=5") or
                    "IL_" not in trace or "[Client.dll!Client.Declared]" not in trace):
                raise ValueError(f"Unexpected failure {message}\n{trace}")
        print(f"Microsoft={count} NovaCLR={count} rejections={len(INPUTS)} recoveries={len(INPUTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True) if args.native else None
    if args.out or args.replay:
        root = (args.out or args.replay).resolve()
        if args.out:
            generate(root)
        verify(root, native)
    elif native:
        with tempfile.TemporaryDirectory(prefix="NovaCLR-generic-implementer-") as tmp:
            root = Path(tmp) / "inputs"
            generate(root)
            verify(root, native)
    else:
        parser.error("provide --native HOST or --out NEW or --replay EXISTING")
