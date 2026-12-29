"""Exercise stream-owned nested types, interface graphs and Type[] lifetimes on .NET and NovaCLR."""

import argparse
import json
import os
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CASES = ("Nested", "Generic", "Visible", "Scoped", "Interfaces", "Qualified", "Inherited",
         "Mutation", "Independent", "Version", "Retry", "Extensions", "Lifetime")


def run(work, label, *command, tier=0):
    output = subprocess.run(command, cwd=work, env=dict(os.environ, DOTNET_TieredCompilation=str(tier)),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
    (work / (label + ".log")).write_bytes(output.stdout)
    lines = output.stdout.decode("utf-8", errors="replace").splitlines()
    if output.returncode:
        raise RuntimeError(f"{label} failed ({output.returncode})\n" + "\n".join(lines))
    return lines


def prepare(work, dotnet):
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    names = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO", "System.Collections",
             "System.Reflection.TypeExtensions")

    def compile_file(folder, name, *options, exe=False):
        assembly = work / folder / (name + ".dll")
        assembly.parent.mkdir(parents=True, exist_ok=True)
        run(work, folder, "dotnet", csc, "-nologo", "-langversion:14", "-nullable:enable",
            "-deterministic", "-optimize+", "-target:exe" if exe else "-target:library",
            *(f"-r:{pack / (n + '.dll')}" for n in names), f"-out:{assembly}",
            HERE / (name + ".cs"), *options)
        return assembly

    left = compile_file("first", "Shapes")
    right = compile_file("later", "Shapes", "-define:NEWER")
    relay = compile_file("relay", "Forward", f"-r:{left}")
    strict = compile_file("strict", "Forward", f"-r:{right}")
    entry = compile_file("entry", "NestedTypes", f"-resource:{left},Initial.dll", f"-resource:{right},Later.dll",
                         f"-resource:{relay},Relay.dll", f"-resource:{strict},Strict.dll", exe=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    entry.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    if (set(entry.parent.glob("*.dll")) != {entry} or left.read_bytes() == right.read_bytes() or
            relay.read_bytes() == strict.read_bytes()):
        raise ValueError("unexpected adjacent files or identical fixtures")
    expected = ["\t".join(["NestedTypes", method, *(str(x ^ 15) for x in INPUTS)]) for method in CASES]
    for tier in (0, 1):
        lines = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, entry, tier=tier)
        if lines != [FX, *expected]:
            raise ValueError(f"reference drift for tier={tier}\n" + "\n".join(lines))
        print(f".NET {FX} tier={tier} passed {len(CASES) * len(INPUTS)} rows", flush=True)
    (work / "cases.tsv").write_text("\n".join(lines[1:]) + "\n", encoding="utf-8", newline="\n")


def replay(work, native, label, dotnet):
    expected = [f"PASS NestedTypes::{method} {len(INPUTS)}" for method in CASES]
    expected.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES)*len(INPUTS)} exceptions=0")
    shared = dotnet / "shared/Microsoft.NETCore.App" / FX
    modes = (("plain", ()), ("older", (work / "first/Shapes.dll", work / "relay/Forward.dll")),
             ("later", (work / "strict/Forward.dll", work / "later/Shapes.dll")),
             ("framework", (shared / "System.Runtime.dll", shared / "System.Private.CoreLib.dll")))
    for mode, dependencies in modes:
        inputs = [arg for path in dependencies for arg in ("--load", path)]
        lines = run(work, f"{label}-{mode}", native, *inputs, work / "entry/NestedTypes.dll", work / "cases.tsv")
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reuse", action="store_true")
    parser.add_argument("--label", default="native")
    args = parser.parse_args()
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=True)
    if not args.reuse:
        prepare(work, args.dotnet.resolve())
    if args.native:
        replay(work, args.native.resolve(strict=True), args.label, args.dotnet.resolve())
