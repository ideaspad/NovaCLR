"""Trace CoreLib exception initialization from a separate application assembly."""

import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
TYPES = ("Byte", "Int16", "Int32", "Int64", "IntPtr", "SByte", "UInt16", "UInt32", "UInt64", "UIntPtr")
PLAIN = ("Default", "Text", "NullMessage", "Recover", "Unwind", "Local")


def compile_cases(work, debug, sources):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "CatchCases.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    flags = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-warnaserror+", "-deterministic+",
             "-langversion:14", *(["-optimize-", "-debug:portable"] if debug else ["-optimize+"]),
             *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    modules = ("BorrowExtensions.cs", "FailureLibrary.cs")
    shutil.copyfile(sources / modules[0], work / modules[0])
    shutil.copyfile(HERE / modules[1], work / modules[1])
    subprocess.run([*flags, "-target:library", "-out:Faults.dll", *modules], cwd=work, timeout=120, check=True)
    for name in ("Oracle.cs", "PlainCases.cs"):
        shutil.copyfile(HERE / name, work / name)
    template = (sources / "WordCases.cs").read_text(encoding="utf8")
    for name in TYPES:
        source = template.replace("WordCases", name + "Cases").replace("System.Int16", "System." + name)
        (work / (name + "Cases.cs")).write_text(source, encoding="utf8")
    subprocess.run([*flags, "-r:Faults.dll", "-out:CatchCases.dll",
                    *sorted(p.name for p in work.glob("*.cs") if p.name not in modules)],
                   cwd=work, timeout=120, check=True)
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "CatchCases.dll"], cwd=work, stdout=stream, timeout=90, check=True)
    lines = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    expected = [(name + "Cases", "Resume") for name in TYPES] + [("PlainCases", m) for m in PLAIN]
    actual = [tuple(row.split("\t")[:2]) for row in lines]
    if sorted(expected) != sorted(actual) or any(len(row.split("\t")) != 7 for row in lines):
        raise ValueError("incomplete reference matrix")
    return lines


def key(row):
    return "::".join(row.split("\t")[:2])


def trace_rows(path):
    with path.open(encoding="utf8", newline="") as stream:
        return list(csv.reader(stream, delimiter="\t"))


def check_trace(work, fw, sites, entries, events):
    app, lib, core = [hashlib.sha256(file.read_bytes()).hexdigest()
                      for file in (work / "CatchCases.dll", work / "Faults.dll", fw / "System.Private.CoreLib.dll")]
    if any(len(row) not in (8, 9) or row[0] not in entries for row in events):
        raise ValueError("unexpected event")
    for entry in entries:
        name = entry.split("::")[1]
        rows = [row for row in events if row[0] == entry]
        if name == "Local":
            if rows:
                raise ValueError("local arithmetic linked a dependency")
            continue
        library = "FailureLibrary::" + ("Default" if name == "Unwind" else name)
        if name == "Resume":
            library = "BorrowExtensions::ExchangeAndThrow"
        overload = 1 if name in ("NullMessage", "Text") else 0
        ctor = f"System.InvalidOperationException::.ctor/{overload}"
        base = "System.SystemException::.ctor/1"
        message, basic = "System.Exception::.ctor/1", "System.Exception::.ctor/0"
        setter = "System.Exception::set_HResult"
        getter = "System.SR::get_Arg_InvalidOperationException"
        expected = []

        def add(source, caller, target, callee, event):
            expected.append([source, sites[caller], target, sites[callee], callee.split("/")[0], event])

        add(app, entry, lib, library, "enter")
        if name == "Resume":
            for verb in ("enter", "return"):
                add(lib, library, lib, "BorrowExtensions::Exchange", verb)
        add(lib, library, core, ctor, "enter")
        if name != "Text":
            add(core, ctor, core, getter, "enter")
            add(core, getter, core, "System.SR::GetResourceString", "service")
            add(core, ctor, core, getter, "return")
        add(core, ctor, core, base, "enter")
        add(core, base, core, message, "enter")
        add(core, message, core, basic, "enter")
        for verb in ("enter", "return"):
            add(core, basic, core, "System.Object::.ctor/0", verb)
        add(core, message, core, basic, "return")
        add(core, base, core, message, "return")
        for verb in ("enter", "return"):
            add(core, base, core, setter, verb)
        add(core, ctor, core, base, "return")
        for verb in ("enter", "return"):
            add(core, ctor, core, setter, verb)
        add(lib, library, core, ctor, "return")
        add(lib, library, lib, library, "throw")
        add(app, entry, lib, library, "return" if name == "Recover" else "unwind")
        if name == "Resume":
            for verb in ("enter", "return"):
                add(app, entry, lib, "BorrowExtensions::Take", verb)
        elif name in ("Default", "NullMessage"):
            for verb in ("enter", "return"):
                add(app, entry, core, "System.String::get_Length", verb)
        elif name == "Text":
            # After unwinding, the caller compares the original message in
            # CoreLib. Keep this separate from the constructor's SR path.
            operator = "System.String::op_Inequality"
            add(app, entry, core, operator, "enter")
            for verb in ("enter", "return"):
                add(core, operator, core, "System.String::Equals", verb)
            add(app, entry, core, operator, "return")
        elif name == "Unwind":
            for _ in range(2):
                add(app, entry, lib, "FailureLibrary::Next", "")
        actual = [r[1:3] + r[5:8] + [r[8] if len(r) == 9 else ""] for r in rows]
        if actual != expected * 5:
            raise ValueError(entry + " changed image, method token, resource dispatch or unwinding order")
        for row in rows:
            if row[1] == lib and row[5] == core:
                if row[3:5] != [sites[library + "@site"], sites[library + "@operand"]]:
                    raise ValueError(entry + " wrong constructor MemberRef")
            elif row[1] == core and row[4] != row[6]:
                raise ValueError(entry + " changed CoreLib edge")
            if name == "Text" and row[7] in ("System.String::op_Inequality", "System.String::Equals"):
                caller = entry if row[1] == app else "System.String::op_Inequality"
                if row[3:5] != [sites[caller + "@site"], sites[caller + "@operand"]]:
                    raise ValueError(entry + " changed message comparison site")


def execute(host, label, work, fw, lines, variant):
    stem = label + "-" + variant
    sites = dict(trace_rows(work / "sites.tsv"))
    lib = work / "Faults.dll"
    facade, core = fw / "System.Runtime.dll", fw / "System.Private.CoreLib.dll"
    registrations = {"full": [lib, facade, core], "no-library": [facade, core],
                     "no-core": [lib, facade], "no-facade": [lib, core], "application": [lib]}
    load = [arg for dll in registrations[variant] for arg in ("--load", dll)]
    index = {key(line): line for line in lines}
    negative = variant != "full"
    controls = ["ByteCases::Resume", "PlainCases::Default"]
    selected = [*controls, "PlainCases::Local"] if negative else list(index)
    accepted = selected[2:] if negative else selected
    cases = work / (stem + ".tsv")
    cases.write_text("".join(index[name] + "\n" for name in selected), encoding="ascii")
    paths = [work / (stem + "-raw.tsv"), work / (stem + "-managed.tsv")] if label == "audit" else []
    proc = subprocess.run([host, *load, work / "CatchCases.dll", cases, *paths],
                          cwd=work, capture_output=True, timeout=150)
    (work / (stem + ".log")).write_bytes(proc.stdout + proc.stderr)
    expected = ["PASS " + entry + " 5" for entry in accepted]
    expected.append(f"NovaCLR priority methods={len(selected)} rows={len(selected) * 5} exceptions=0")
    if proc.returncode != int(negative) or proc.stdout.decode("ascii").splitlines() != expected:
        raise ValueError(stem + " changed invocation results")
    diagnostics = []
    if negative:
        for entry in controls:
            generic = entry == "ByteCases::Resume"
            reason = "assembly: missing identity"
            if variant == "no-library":
                reason = "unsupported MethodSpec substitution" if generic else "unbound external method"
            if variant == "no-library" or (variant == "no-core" and generic):
                image, caller = "CatchCases.dll", entry
            else:
                image = "Faults.dll"
                caller = "BorrowExtensions::ExchangeAndThrow" if generic else "FailureLibrary::Default"
            inputs = (0, 1, -1, -2147483648, 2147483647)
            for x, y in zip(inputs, map(int, index[entry].split("\t")[2:]), strict=True):
                sentinel = 2147483647 if y == -2147483648 else -2147483648
                diagnostics.append(f"{entry} input={x} expected={y} actual={sentinel} status=5")
                diagnostics.append(f"  invoke: 0x{sites[caller]} {sites[caller + '@site']}: {reason} "
                                   f"[{image}!{caller.replace('::', '.')}]")
    if proc.stderr.decode("ascii").splitlines() != diagnostics:
        raise ValueError(stem + " wrong failure site, status or sentinel")
    if paths:
        raw, events = map(trace_rows, paths)
        if negative and (raw or events):
            raise ValueError(stem + " unresolved constructor began execution")
        check_trace(work, fw, sites, accepted, events)


def verify(args, output):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    fw = dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
    for mode in ("Release", "Debug"):
        work = output / mode
        work.mkdir()
        lines = compile_cases(work, mode == "Debug", args.sources.resolve(strict=True))
        for label, host in (("plain", args.plain), ("audit", args.audit)):
            for variant in ("full", "no-library", "no-core", "no-facade", "application"):
                execute(host.resolve(strict=True), label, work, fw, lines, variant)
        print(f"PASS {mode} per host: {5 * len(lines)} results, 40 rejected, 20 recovered")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--sources", type=Path, default=HERE.parent / "generic_borrows")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args, args.output.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="linked-exceptions-") as folder:
            verify(args, Path(folder).resolve())


if __name__ == "__main__":
    main()
