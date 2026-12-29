"""Check module initialization across a helper chain and a three-assembly cycle."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
MODES = ("normal", "module_fault", "call_fault")


def run(work, label, *command, tier=0, expected=0):
    result = subprocess.run(command, env=dict(os.environ, DOTNET_TieredCompilation=str(tier)),
                            cwd=work, capture_output=True, timeout=180, encoding="utf-8", errors="replace")
    (work / (label + ".out")).write_text(result.stdout, encoding="utf-8")
    (work / (label + ".err")).write_text(result.stderr, encoding="utf-8")
    if result.returncode != expected:
        raise RuntimeError(f"{label} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines()


def build(work):
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    refs = ("System.Runtime", "System.Console")

    def image(mode, name, flags, *dependencies, exe=False):
        target = work / mode / (name + ".dll")
        target.parent.mkdir(parents=True, exist_ok=True)
        unit = "ModuleChain.cs" if exe else "Modules.cs"
        run(work, mode + "-" + name, dotnet, csc, "-noconfig", "-nologo", "-nostdlib+", "-langversion:14",
            "-optimize+", "-deterministic+", "-warnaserror+", "-target:exe" if exe else "-target:library",
            *(f"-r:{pack / (ref + '.dll')}" for ref in refs), *(f"-r:{dep}" for dep in dependencies),
            f"-out:{target}", f"-define:{flags}", HERE / unit)
        print("Built", target, flush=True)
        return target

    # Only the public surface is needed to form the initial back edge.
    stub = image("stub", "First", "FIRST;STUB")
    third = image("normal", "Third", "NORMAL", stub)
    second = image("normal", "Second", "SECOND", third)
    first = image("normal", "First", "FIRST", second)
    app = image("normal", "ModuleChain", "CLIENT", first, second, third, exe=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    app.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    for mode in (*MODES[1:], "denied"):
        image(mode, "Third", mode.upper(), first)
        for name in ("First.dll", "Second.dll", "ModuleChain.dll", "ModuleChain.runtimeconfig.json"):
            shutil.copyfile(work / "normal" / name, work / mode / name)


def methods(order):
    return ["Read" + order, "ReadA", "ReadC", "ReadB", "Identity", "ReadC", "ReadA", "ReadB"]


def expected(mode, order):
    # Probe encodes stage, snapshot, initializer runs and method calls.
    # Starting at C exposes the completed stage of A on the back edge.
    values = {"ReadA": 4236101, "ReadB": 2000101, "ReadC": 3047101 if order == "C" else 3017101}
    if mode == "module_fault":
        values["ReadC"] = -1
        if order != "C":
            values["ReadA"] = -2
    if mode == "call_fault":
        values["ReadA"] = -1
        if order == "C":
            values["ReadC"] = -2
    values["Identity"] = 11 if values["ReadA"] < 0 and values["ReadC"] < 0 else 7
    rows = [FX]
    for i, method in enumerate(methods(order)):
        # B is initialized independently before either caller executes.
        value = 2000100 if not i and order == "B" else values[method]
        rows.append("\t".join(["Chain", method, *(str(x ^ value) for x in INPUTS)]))
    return rows


def oracle(work):
    for mode in MODES:
        folder = work / mode
        for order in "ABC":
            for tier in (0, 1):
                rows = run(folder, f"reference-{order}-{tier}", "dotnet", "--fx-version", FX,
                           "ModuleChain.dll", order, tier=tier)
                if rows != expected(mode, order):
                    raise ValueError(f"reference mismatch {mode} {order} {tier} {rows}")
            print(".NET", mode, order, [row.split("\t")[2] for row in rows[1:]], flush=True)
            (folder / (order + ".tsv")).write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")


def replay(work, native, checks):
    for mode in MODES:
        folder = work / mode
        for order in "ABC":
            wanted = [f"PASS Chain::{name} {len(INPUTS)}" for name in methods(order)]
            wanted.append("NovaCLR priority methods=8 rows=40 exceptions=0")
            for label, images in (("forward", ("First", "Second", "Third")), ("reverse", ("Third", "Second", "First"))):
                deps = [arg for name in images for arg in ("--load", folder / (name + ".dll"))]
                actual = run(folder, label + order, native, *deps, folder / "ModuleChain.dll", folder / (order + ".tsv"))
                if actual != wanted:
                    raise ValueError(f"unexpected {mode} {order} {label} {actual}")
            print("NovaCLR", mode, order, "both registration orders", flush=True)
    normal = work / "normal"
    rows = run(work, "checks", checks, normal / "ModuleChain.dll", normal / "First.dll",
               normal / "Second.dll", normal / "Third.dll", work / "module_fault/Third.dll",
               work / "call_fault/Third.dll", work / "denied/Third.dll")
    if rows != ["Depth 11, instructions 96", "Module chain guards, signatures, limits and preflight OK"]:
        raise ValueError(f"unexpected guard or budget check {rows}")
    print(*rows, sep="\n", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--checks", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=True)
    build(work)
    oracle(work)
    replay(work, args.native.resolve(strict=True), args.checks.resolve(strict=True))
