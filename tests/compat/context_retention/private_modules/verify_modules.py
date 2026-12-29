"""Compile private metadata inputs separately, then compare two .NET modes and a NovaCLR host."""

import argparse
import json
import os
from pathlib import Path
import subprocess

FX = "10.0.14"
SDK = "10.0.403"
HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
METHODS = ("Manifest", "RoundTrip", "Nested", "Parallel", "Version", "Retry", "Invalid", "Lifetime",
           "OnlyArguments", "Member")


def run(work, name, *args, tier=0):
    env = dict(os.environ, DOTNET_TieredCompilation=str(tier))
    output = subprocess.run(args, cwd=work, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, check=False)
    (work / (name + ".log")).write_bytes(output.stdout)
    lines = output.stdout.decode("utf-8", errors="replace").splitlines()
    if output.returncode:
        raise RuntimeError(f"{name} failed ({output.returncode})\n" + "\n".join(lines))
    return lines


def prepare(work, dotnet):
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    framework = ("System.Runtime", "System.Runtime.Loader", "System.Console",
                 "System.Reflection.Metadata", "System.Collections.Immutable")

    def compile_file(folder, name, *args, exe=False):
        target = work / folder / (name + ".dll")
        target.parent.mkdir(parents=True, exist_ok=True)
        run(work, f"{folder}-{name}", "dotnet", csc, "-nologo", "-optimize+", "-langversion:14",
            "-nullable:enable", "-deterministic", "-target:exe" if exe else "-target:library",
            *(f"-r:{pack / (assembly + '.dll')}" for assembly in framework),
            f"-out:{target}", HERE / (name + ".cs"), *args)
        if exe:
            config = {"runtimeOptions": {"tfm": "net10.0", "framework": {
                "name": "Microsoft.NETCore.App", "version": FX}}}
            target.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
        return target

    old = compile_file("old", "Payload", "-define:OLDER")
    new = compile_file("new", "Payload")
    first = compile_file("first", "Importer", f"-r:{old}")
    second = compile_file("second", "Importer", f"-r:{new}")
    helper = compile_file("tools", "ReadTokens", exe=True)
    tokens = work / "Tokens.cs"
    with tokens.open("w", encoding="utf-8") as output:
        for name, module in (("First", first), ("Second", second)):
            rows = run(work, f"tokens-{name}", "dotnet", "--fx-version", FX, helper, module, name)
            print(*rows, sep="\n", file=output)
    entry = compile_file("entry", "PrivateModules", tokens, f"-resource:{old},Old.dll",
                         f"-resource:{new},New.dll", f"-resource:{first},First.dll",
                         f"-resource:{second},Second.dll", exe=True)
    if set(entry.parent.glob("*.dll")) != {entry}:
        raise ValueError("entry must not contain dependency files")
    expected = ["\t".join(["PrivateModules", method, *(str(x ^ 15) for x in INPUTS)])
                for method in METHODS]
    for tier in (0, 1):
        lines = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, entry, tier=tier)
        if lines != [FX, *expected]:
            raise ValueError(f"reference drift for tier={tier}\n" + "\n".join(lines))
        print(f".NET {FX} tier={tier} passed {len(METHODS) * len(INPUTS)} observations")
    (work / "cases.tsv").write_text("\n".join(lines[1:]) + "\n", encoding="utf-8", newline="\n")


def replay(work, native, label):
    wanted = [f"PASS PrivateModules::{method} {len(INPUTS)}" for method in METHODS]
    wanted.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS)*len(INPUTS)} exceptions=0")
    for mode, dependencies in (("plain", ()), ("decoys", ("second/Importer.dll", "old/Payload.dll"))):
        args = [arg for path in dependencies for arg in ("--load", work / path)]
        lines = run(work, f"{label}-{mode}", native, *args, work / "entry/PrivateModules.dll",
                    work / "cases.tsv")
        if lines != wanted:
            raise ValueError(f"unexpected {mode} results\n" + "\n".join(lines))
        print(mode, lines[-1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reuse", action="store_true")
    parser.add_argument("--label", default="native")
    options = parser.parse_args()
    work = options.output.resolve()
    work.mkdir(parents=True, exist_ok=True)
    if not options.reuse:
        prepare(work, options.dotnet.resolve())
    if options.native:
        replay(work, options.native.resolve(strict=True), options.label)
