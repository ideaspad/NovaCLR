"""Compare private TypeSpec reflection to .NET 10.0.14 in isolated loaders."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
MIXED = ("CrossImage", "Retained")
PLAIN = ("Identity", "Names", "Lookup", "Substitute", "Visibility", "Independent", "Retry")
CASES = (*PLAIN, "Arguments", "GenericBase", "Environments", "Ranks", "Matrix", "Nested", "Scalars",
         "Lifetime", "ArgumentRoot")


def run(work, label, *command, tier=0):
    output = subprocess.run(command, cwd=work, env=dict(os.environ, DOTNET_TieredCompilation=str(tier)),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180, check=False)
    (work / (label + ".log")).write_bytes(output.stdout)
    lines = output.stdout.decode("utf-8", errors="replace").splitlines()
    if output.returncode:
        raise RuntimeError(f"{label} failed ({output.returncode})\n" + "\n".join(lines))
    return lines


def prepare(work, dotnet):
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    names = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO", "System.Collections",
             "System.Reflection.Metadata", "System.Collections.Immutable")

    def compile_file(folder, name, *options, exe=False):
        assembly = work / folder / (name + ".dll")
        assembly.parent.mkdir(parents=True, exist_ok=True)
        run(work, folder + "-" + name, "dotnet", csc, "-nologo", "-langversion:14", "-nullable:enable",
            "-deterministic", "-optimize+", "-target:exe" if exe else "-target:library",
            *(f"-r:{pack / (n + '.dll')}" for n in names), f"-out:{assembly}",
            HERE / (name + ".cs"), *options)
        if exe:
            config = {"runtimeOptions": {"tfm": "net10.0", "framework": {
                "name": "Microsoft.NETCore.App", "version": FX}}}
            assembly.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
        return assembly

    first = compile_file("first", "Ports")
    later = compile_file("later", "Ports", "-define:UPDATE")
    routes = compile_file("routes", "Routes", f"-r:{first}")
    helper = compile_file("tools", "ReadTokens", exe=True)
    tokens = work / "Tokens.cs"
    rows = run(work, "metadata", "dotnet", "--fx-version", FX, helper, routes)
    tokens.write_text("\n".join(rows) + "\n", encoding="utf8")
    entry = compile_file("entry", "ClosedInterfaces", tokens, f"-resource:{first},First.dll",
                         f"-resource:{later},Later.dll", f"-resource:{routes},Routes.dll", exe=True)
    if set(entry.parent.glob("*.dll")) != {entry} or first.read_bytes() == later.read_bytes():
        raise ValueError("unexpected adjacent files or identical fixtures")
    expected = ["\t".join(["ClosedInterfaces", method, *(str(x ^ 15) for x in INPUTS)]) for method in CASES]
    for tier in (0, 1):
        lines = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, entry, tier=tier)
        if lines != [FX, *expected]:
            raise ValueError(f"reference drift for tier={tier}\n" + "\n".join(lines))
        print(f".NET {FX} tier={tier} passed {len(CASES) * len(INPUTS)} rows", flush=True)
    (work / "cases.tsv").write_text("\n".join(lines[1:]) + "\n", encoding="utf-8", newline="\n")
    (work / "plain.tsv").write_text("\n".join(lines[1:1+len(PLAIN)]) + "\n", encoding="utf-8", newline="\n")

    # Build a separate application so the original private-only fixture
    # still has no dependency next to its entry image.
    imports = compile_file("mixed", "Ports", "-define:MIXED",
                           HERE.parents[1] / "closed_generic_derived/Derived.cs",
                           HERE.parent / "linked_exception_construction/FailureLibrary.cs")
    bridge = compile_file("mixed", "ClosedInterfaces", "-define:MIXED", tokens,
                          f"-r:{imports}", f"-resource:{imports},Copy.dll", exe=True)
    expected = ["\t".join(["ClosedInterfaces", method, *(str(x ^ 15) for x in INPUTS)]) for method in MIXED]
    for tier in (0, 1):
        lines = run(work, f"mixed-reference-{tier}", "dotnet", "--fx-version", FX, bridge, tier=tier)
        if lines != [FX, *expected]:
            raise ValueError(f"mixed reference drift for tier={tier}\n" + "\n".join(lines))
        print(f"mixed .NET {FX} tier={tier} passed {len(MIXED) * len(INPUTS)} rows", flush=True)
    (work / "mixed.tsv").write_text("\n".join(lines[1:]) + "\n", encoding="utf-8", newline="\n")


def check_mixed(work, shared, raw, managed):
    sites = dict(line.split("\t") for line in (work / "mixed-sites.tsv").read_text(encoding="utf-8-sig").splitlines())
    app, lib, core = [hashlib.sha256(p.read_bytes()).hexdigest() for p in
                      (work / "mixed/ClosedInterfaces.dll", work / "mixed/Ports.dll", shared / "System.Private.CoreLib.dll")]
    ctor = "System.InvalidOperationException::.ctor"
    pick = "Projected.Channel`2::Pick"
    events = [line.split("\t") for line in managed.decode("utf-8-sig").splitlines()]
    calls = [line.split("\t") for line in raw.decode("utf-8-sig").splitlines()]
    if any(len(v) not in (8, 9) for v in events) or any(len(v) != 6 for v in calls):
        raise ValueError("invalid mixed trace")
    for name in MIXED:
        entry = "ClosedInterfaces::" + name
        first = name == "CrossImage"
        target = "Text" if first else "Default"
        overload = "Message" if first else "Empty"
        failure = "FailureLibrary::" + target
        callee = (app, sites[name], lib, sites[target], failure)
        init = (lib, sites[target], core, sites[overload], ctor)
        base = (app, sites["Override"], lib, sites["Base"], pick)
        thrown = (lib, sites[target], lib, sites[target], failure)
        # The second entry calls the retained delegate during finally and
        # once after the catch. Both calls go through the original override.
        expected = [(*callee, "enter"), (*init, "enter"), (*init, "return"),
                    (*thrown, "throw"), (*callee, "unwind")]
        expected += [(*base, "enter"), (*base, "return")] * (1 if first else 2)
        selected = [v for v in events if v[0] == entry]
        actual = [tuple(v[1:3] + v[5:]) for v in selected if v[7] in (failure, ctor, pick)]
        if actual != expected * len(INPUTS):
            raise ValueError(entry + " changed constructor, exception unwind or closed base slot")
        resources = [v for v in selected if v[7:] == ["System.SR::GetResourceString", "service"]]
        if len(resources) != (0 if first else len(INPUTS)):
            raise ValueError(entry + " changed exception message source")
        forwards = [v for v in calls if v[4] == entry and v[0] == "Reversed`2::Pick" and v[2] == "28"]
        if len(forwards) != len(INPUTS) * (1 if first else 2) or any(
                v[5] != sites["Override"] or not v[3].startswith("2B") for v in forwards):
            raise ValueError(entry + " did not execute the closed override MethodSpec")
    print(f"mixed trace {len(calls)} raw and {len(events)} managed events", flush=True)


def replay(work, native, label, dotnet, audit):
    shared = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = (shared / "System.Runtime.dll", shared / "System.Private.CoreLib.dll")
    modes = (("framework", core), ("first", (*core, work / "first/Ports.dll", work / "routes/Routes.dll")),
             ("later", (work / "routes/Routes.dll", work / "later/Ports.dll", *reversed(core))), ("plain", ()))
    for mode, dependencies in modes:
        cases = CASES if dependencies else PLAIN
        expected = [f"PASS ClosedInterfaces::{method} {len(INPUTS)}" for method in cases]
        expected.append(f"NovaCLR priority methods={len(cases)} rows={len(cases)*len(INPUTS)} exceptions=0")
        inputs = [arg for path in dependencies for arg in ("--load", path)]
        lines = run(work, f"{label}-{mode}", native, *inputs, work / "entry/ClosedInterfaces.dll",
                    work / ("cases.tsv" if dependencies else "plain.tsv"))
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)

    previous = None
    imports = work / "mixed/Ports.dll"
    for mode, dependencies in (("mixed-first", (imports, *core)), ("mixed-last", (*reversed(core), imports))):
        inputs = [arg for path in dependencies for arg in ("--load", path)]
        lines = run(work, f"{label}-{mode}", native, *inputs, work / "mixed/ClosedInterfaces.dll",
                    work / "mixed.tsv")
        expected = [f"PASS ClosedInterfaces::{method} {len(INPUTS)}" for method in MIXED]
        expected.append(f"NovaCLR priority methods={len(MIXED)} rows={len(MIXED)*len(INPUTS)} exceptions=0")
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)

        if audit:
            stem = f"{label}-{mode}-audit"
            paths = [work / (stem + suffix) for suffix in ("-raw.tsv", "-managed.tsv")]
            traced = run(work, stem, audit, *inputs, work / "mixed/ClosedInterfaces.dll", work / "mixed.tsv", *paths)
            if traced != expected:
                raise ValueError(f"unexpected {mode} audit result")
            traces = [path.read_bytes() for path in paths]
            if previous is not None and traces != previous:
                raise ValueError("mixed trace depends on dependency registration order")
            check_mixed(work, shared, *traces)
            previous = traces


def verify(work, args):
    if not args.reuse:
        prepare(work, args.dotnet.resolve())
    if args.native:
        audit = args.audit.resolve(strict=True) if args.audit else None
        replay(work, args.native.resolve(strict=True), args.label, args.dotnet.resolve(), audit)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reuse", action="store_true")
    parser.add_argument("--label", default="native")
    args = parser.parse_args()
    if args.audit and not args.native:
        parser.error("--audit requires --native")
    if args.reuse and not args.output:
        parser.error("--reuse requires --output")
    if args.output:
        args.output.mkdir(parents=True, exist_ok=args.reuse)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="private-interfaces-") as folder:
            verify(Path(folder).resolve(), args)
