"""Compare method-returned System.Type[] identities and collectible loader roots."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
PLAIN = ("Alias", "Edges", "Recovery", "StackRoot", "Collection")
CASES = (*PLAIN, "Reload")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def execute(output, label, *args, tier=0):
    result = subprocess.run(args, cwd=output, env=dict(os.environ, DOTNET_TieredCompilation=str(tier)),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
    (output / f"{label}.log").write_bytes(result.stdout)
    lines = result.stdout.decode("utf-8", errors="replace").splitlines()
    if result.returncode:
        raise RuntimeError(f"{label} failed with {result.returncode}\n" + "\n".join(lines))
    return lines


def prepare(output, dotnet):
    pack = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO", "System.Collections")

    def build(folder, name, *options, exe=False):
        path = output / folder / (name + ".dll")
        path.parent.mkdir(exist_ok=True)
        execute(output, f"compile-{folder}", dotnet / "dotnet.exe", csc, "-nologo", "-langversion:14",
                "-nullable:enable", "-deterministic", "-optimize+", "-warnaserror+",
                "-target:exe" if exe else "-target:library",
                *(f"-r:{pack / (ref + '.dll')}" for ref in refs), f"-out:{path}", HERE / (name + ".cs"), *options)
        return path

    first = build("first", "Parcel")
    later = build("later", "Parcel", "-define:LATER")
    entry = build("entry", "ReturnedTypes", f"-resource:{first},First.dll", f"-resource:{later},Later.dll", exe=True)
    if set(entry.parent.glob("*.dll")) != {entry} or first.read_bytes() == later.read_bytes():
        raise ValueError("unexpected adjacent images or duplicate private versions")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    entry.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    expected = ["\t".join(["ReturnedTypes", name, *(str(x ^ 15) for x in INPUTS)]) for name in CASES]
    for tier in (0, 1):
        rows = execute(output, f"reference-{tier}", dotnet / "dotnet.exe", "--fx-version", FX, entry, tier=tier)
        if rows != [FX, *expected]:
            raise ValueError(f"unexpected .NET {FX} behavior for tier {tier}\n" + "\n".join(rows))
        print(f".NET {FX} tier={tier} passed {len(CASES)*len(INPUTS)} rows", flush=True)
    for name, methods in (("cases", CASES), ("plain", PLAIN)):
        (output / f"{name}.tsv").write_text("\n".join(rows[1:1 + len(methods)]) + "\n",
                                           encoding="utf-8", newline="\n")


def replay(output, dotnet, native, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = (fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll")
    for mode, paths in (("framework", core), ("first", (*core, output / "first/Parcel.dll")),
                        ("later", (output / "later/Parcel.dll", *reversed(core))), ("plain", ())):
        methods = CASES if paths else PLAIN
        expected = [f"PASS ReturnedTypes::{name} {len(INPUTS)}" for name in methods]
        expected.append(f"NovaCLR priority methods={len(methods)} rows={len(methods)*len(INPUTS)} exceptions=0")
        options = [item for path in paths for item in ("--load", path)]
        lines = execute(output, f"{label}-{mode}", native, *options, output / "entry/ReturnedTypes.dll",
                        output / ("cases.tsv" if paths else "plain.tsv"))
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)


def verify(work, args):
    work.mkdir(exist_ok=True, parents=True)
    root = args.dotnet.resolve(strict=True)
    if not args.reuse:
        prepare(work, root)
    if args.native:
        replay(work, root, args.native.resolve(strict=True), args.label)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--dotnet", default=Path("C:/Program Files/dotnet"), type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--label", default="native")
    parser.add_argument("--reuse", action="store_true")
    args = parser.parse_args()
    if args.output:
        verify(args.output.resolve(), args)
    elif args.reuse:
        parser.error("--reuse requires --output")
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-returned-types-") as temp:
            verify(Path(temp), args)
