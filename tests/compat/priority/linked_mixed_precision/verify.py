"""Differential checks for application DLL calls with I4/I8/R4/R8 arguments and returns."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
PATHS = {
    "IntResult": ("AsInt", "Shift"),
    "LongResult": ("AsLong", "Shift"),
    "SingleResult": ("AsSingle", "Round"),
    "DoubleResult": ("AsDouble", "Split"),
    "UnsignedLocal": ("Unsigned", "Update"),
    "ByValue": ("Plain",),
    "Local": (),
}
CONTROL = ("IntResult", "SingleResult", "DoubleResult", "Local")


def compile_cases(work, optimize):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    flags = [dotnet, dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll",
             "-nologo", "-nostdlib+", "-noconfig", "-warnaserror+", "-langversion:14", "-deterministic+",
             "-optimize+" if optimize else "-optimize-",
             "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll")]
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "PrecisionCases.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    (work / "wrong").mkdir()
    for filename in ("MixedKernel.cs", "Different.cs", "PrecisionCases.cs", "Oracle.cs"):
        shutil.copyfile(HERE / filename, work / filename)
    for source, prefix in (("MixedKernel.cs", ""), ("Different.cs", "wrong/")):
        subprocess.run([*flags, "-target:library", "-out:" + prefix + "MixedKernel.dll", source],
                       cwd=work, check=True, timeout=120)
    subprocess.run([*flags, "-r:MixedKernel.dll", "-out:PrecisionCases.dll", "PrecisionCases.cs", "Oracle.cs"],
                   cwd=work, check=True, timeout=120)
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "PrecisionCases.dll"], cwd=work, stdout=stream, check=True, timeout=90)
    lines = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    records = [row.split("\t") for row in lines]
    if ([row[:2] for row in records] != [["PrecisionCases", key] for key in PATHS] or
            any(len(row) != len(INPUTS) + 2 for row in records)):
        raise ValueError("incomplete .NET reference matrix")
    # The midpoint and midpoint+1 round to adjacent singles. A transient R8 loses this distinction.
    expected = {name: list(map(int, values)) for _, name, *values in records}
    if expected["SingleResult"][:3] != [4, 20, 4] or expected["DoubleResult"][:3] != [68, 69, 75]:
        raise ValueError("missing single/double precision boundary")
    (work / "controls.tsv").write_text("\n".join(row for row in lines if row.split("\t")[1] in CONTROL) + "\n",
                                      encoding="ascii")
    return expected


def expected_events(work, sites):
    app, library = (hashlib.sha256((work / (name + ".dll")).read_bytes()).hexdigest()
                    for name in ("PrecisionCases", "MixedKernel"))
    for name, chain in PATHS.items():
        entry = caller = "PrecisionCases::" + name
        history = []
        for target in chain:
            token, offset, operand, actual = sites[caller]
            callee = "MixedKernel::" + target
            if actual != target or (caller != entry and operand != sites[callee][0]):
                raise ValueError(caller + " reference call target changed")
            history.append([entry, app if caller == entry else library, token, offset, operand,
                            library, sites[callee][0], callee])
            caller = callee
        if sites[caller][-1] != "-":
            raise ValueError(caller + " expected a leaf method")
        for _ in INPUTS:
            for call in history:
                yield [*call, "enter"]
            for call in reversed(history):
                yield [*call, "return"]


def check(work, host, audit, case, values, sites):
    stem = ("audit-" if audit else "plain-") + case
    wrong = case == "wrong"
    load = [] if case == "missing" else ["--load", "wrong/MixedKernel.dll" if wrong else "MixedKernel.dll"]
    trace = [stem + "-raw.tsv", stem + "-managed.tsv"] if audit else []
    invoke = case == "invoke"
    table = "oracle.tsv" if invoke else "controls.tsv"
    proc = subprocess.run([host, *load, "PrecisionCases.dll", table, *trace], cwd=work,
                          capture_output=True, timeout=90)
    (work / (stem + ".log")).write_bytes(proc.stdout + proc.stderr)
    count = len(PATHS) if invoke else len(CONTROL)
    stdout = ["PASS PrecisionCases::" + name + " 5" for name in (PATHS if invoke else ("Local",))]
    stdout.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    if proc.returncode != int(not invoke) or proc.stdout.decode("ascii").splitlines() != stdout:
        raise ValueError(stem + " unexpected results, recovery or exit code")
    diagnostics = []
    reason = "assembly: missing identity" if wrong else "unbound external method"
    if not invoke:
        for name in CONTROL[:-1]:
            token, offset = sites["PrecisionCases::" + name][:2]
            for x, y in zip(INPUTS, values[name], strict=True):
                sentinel = 2147483647 if y == -2147483648 else -2147483648
                diagnostics.append(f"PrecisionCases::{name} input={x} expected={y} actual={sentinel} status=5")
                diagnostics.append(f"  invoke: 0x{token} {offset}: {reason} [PrecisionCases.dll!PrecisionCases.{name}]")
    if proc.stderr.decode("ascii").splitlines() != diagnostics:
        raise ValueError(stem + " changed failure location, status or output sentinel")
    if audit:
        events = (work / trace[1]).read_text(encoding="ascii").splitlines()
        if [row.split("\t") for row in events] != (list(expected_events(work, sites)) if invoke else []):
            raise ValueError(stem + " changed call sites, defining images or event order")


def verify(directory, args):
    for mode in ("Release", "Debug"):
        work = directory / mode
        work.mkdir()
        values = compile_cases(work, mode == "Release")
        sites = {name: data for name, *data in
                 (row.split("\t") for row in (work / "sites.tsv").read_text(encoding="ascii").splitlines())}
        for host, audit in ((args.plain, False), (args.audit, True)):
            for case in ("invoke", "missing", "wrong"):
                check(work, host.resolve(strict=True), audit, case, values, sites)
        print(f"PASS {mode} per host: 35 results, 30 refusals, 10 recovery results")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="Keep assemblies, reference rows, logs and traces in a new path")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-mixed-precision-") as temp:
            verify(Path(temp), args)


if __name__ == "__main__":
    main()
