"""Check local closed static delegate variance, reflection and receiver lifetime."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


SDK = "10.0.403"
FX = "10.0.14"
METHODS = ("Simple", "Inherited", "Cell", "Input", "Output", "Wrong", "Lookup", "Callback", "Lifetime")
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)


def run(work, *command, expected_code=0, expected_errors=()):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    proc = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=180)
    if proc.returncode != expected_code or proc.stderr.decode("utf-8").splitlines() != list(expected_errors):
        raise ValueError((proc.stdout + proc.stderr).decode("utf-8", errors="replace"))
    return proc.stdout.decode("utf-8").splitlines()


def prepare(work):
    folder, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
               if line.startswith(f"{SDK} [")]
    refs = folder.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    dll = work / "ClassTargets.dll"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection")
    run(work, "dotnet", folder / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+", "-target:exe",
        f"-out:{dll}", *(f"-r:{refs / (lib + '.dll')}" for lib in libraries),
        Path(__file__).with_name("ClassTargets.cs").resolve())
    framework = {"name": "Microsoft.NETCore.App", "version": FX}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    return dll


def verify(work, dll, native, plain):
    rows = run(work, "dotnet", "--fx-version", FX, dll)
    values = "\t".join(str(x ^ 27) for x in INPUTS)
    if rows != [f"ClassTargets\t{name}\t{values}" for name in (*METHODS, "HiddenCell")]:
        raise ValueError(f"Unexpected .NET {FX} reference {rows}")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    trace = work / "dispatch.tsv"
    if plain and plain.samefile(native):
        raise ValueError("Expected distinct ordinary and trace hosts")
    # Keep the existing unsupported non-public constructed owner separate
    # from valid bindings. It must never reach an interpreted instruction.
    rejected = []
    for x in INPUTS:
        rejected.extend([
            f"ClassTargets::HiddenCell input={x} expected={x ^ 27} actual=-2147483648 status=5",
            "  invoke: 0x0600000D IL_0002: requires a public closed class constructor "
            "[ClassTargets.dll!ClassTargets.HiddenCell]",
        ])
    for host in (plain, native):
        if host is None:
            continue
        out = run(work, host, dll, cases, *([trace] if host == native else []),
                  expected_code=1, expected_errors=rejected)
        expected = [f"PASS ClassTargets::{name} {len(INPUTS)}" for name in METHODS]
        if out != [*expected, "NovaCLR priority methods=10 rows=50 exceptions=0"]:
            raise ValueError(f"Unexpected native output {out}")
        print(host.name, "45 matched, 5 unsupported constructor rejections")
    events = [line.split("\t") for line in trace.read_text(encoding="utf-8").splitlines()]
    if {row[4] for row in events} != {f"ClassTargets::{name}" for name in METHODS}:
        raise ValueError("Unexpected dispatch roots")
    # Resolve the saved field and GC member from the observed methods. A call
    # through the last local delegate must follow the final static release.
    field, = {token for owner, _, op, token, _, _ in events if owner == "ClassTargets::Store" and op == "80"}
    collect, = {token for owner, _, op, token, _, _ in events if owner == "ClassTargets::Release" and op == "28"}
    order = [(owner, op) for owner, _, op, token, root, _ in events if root == "ClassTargets::Lifetime"
             and ((op == "80" and token == field) or (op == "28" and token == collect)
                  or (op == "6F" and owner == "ClassTargets::Release"))]
    pattern = [("Store", "80"), ("Lifetime", "28"), ("Store", "80"), ("Lifetime", "28"),
               ("Release", "80"), ("Release", "28"), ("Release", "6F"), ("Lifetime", "28")]
    if order != [(f"ClassTargets::{owner}", op) for _ in INPUTS for owner, op in pattern]:
        raise ValueError(f"Wrong target lifetime order {order}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="class-targets-") as root:
        directory = Path(root)
        verify(directory, prepare(directory), args.native.resolve(strict=True),
               args.plain and args.plain.resolve(strict=True))
