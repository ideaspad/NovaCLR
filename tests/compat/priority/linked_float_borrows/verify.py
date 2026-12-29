"""Verify R4/R8 forwarding, field aliases and writes across an exception unwind."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
# Public entry -> method issuing the cross-image call, method in the kernel.
CALLS = {
    "DirectAlias": ("DirectAlias", "Echo"),
    "ForwardedAlias": ("LocalAlias", "Echo"),
    "AliasedOutput": ("LocalSplit", "Split"),
    "SeparateOutput": ("LocalSplit", "Split"),
    "Read": ("LocalRead", "Observe"),
    "LocalCatch": ("LocalWrite", "Forward"),
    "StaticAlias": ("StaticAlias", "Echo"),
    "StaticCatch": ("LocalWrite", "Forward"),
    "FieldOutput": ("LocalSplit", "Split"),
    "FieldCatch": ("FieldCatch", "Forward"),
    "FieldRoots": ("CollectAndWrite", "Forward"),
}
CONTROL = "DirectionControl"


def compile_cases(work, optimize):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    flags = [dotnet, dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll",
             "-nologo", "-nostdlib+", "-noconfig", "-warnaserror+", "-langversion:14", "-deterministic+",
             "-optimize+" if optimize else "-optimize-",
             "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll")]
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "FloatCases.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    (work / "changed").mkdir()
    for filename in ("FloatKernel.cs", "ChangedDirection.cs", "FloatCases.cs", "Oracle.cs"):
        shutil.copyfile(HERE / filename, work / filename)
    for source, prefix in (("FloatKernel.cs", ""), ("ChangedDirection.cs", "changed/")):
        subprocess.run([*flags, "-target:library", "-out:" + prefix + "FloatKernel.dll", source],
                       cwd=work, check=True, timeout=120)
    subprocess.run([*flags, "-r:FloatKernel.dll", "-out:FloatCases.dll", "FloatCases.cs", "Oracle.cs"],
                   cwd=work, check=True, timeout=120)
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "FloatCases.dll"], cwd=work, stdout=stream, check=True, timeout=90)
    lines = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    rows = [line.split("\t") for line in lines]
    if ([row[:2] for row in rows] != [["FloatCases", name] for name in (*CALLS, CONTROL, "Recover")] or
            any(len(row) != 2 + len(INPUTS) for row in rows)):
        raise ValueError("incomplete reference table")
    values = {name: list(map(int, result)) for _, name, *result in rows}
    if (values["DirectAlias"] != values["ForwardedAlias"] or values["DirectAlias"] != values["StaticAlias"] or
            values["AliasedOutput"] != values["FieldOutput"] or values["LocalCatch"] != values["StaticCatch"] or
            values["LocalCatch"] != values["FieldCatch"] or values["LocalCatch"][:2] != [90, 221] or
            values["FieldRoots"] != values["LocalCatch"] or values["SeparateOutput"][:3] != [20, 21, 27]):
        raise ValueError("alias, single rounding or pre-throw write is not observable")
    for label, methods in (("invoke", CALLS), ("marker", (CONTROL, "Recover")), ("changed", ("Read", "Recover"))):
        selected = [line for line in lines if line.split("\t")[1] in methods]
        (work / (label + ".tsv")).write_text("\n".join(selected) + "\n", encoding="ascii")
    return values


def expected_events(work, sites):
    app, kernel = (hashlib.sha256((work / (name + ".dll")).read_bytes()).hexdigest()
                   for name in ("FloatCases", "FloatKernel"))
    forward = sites["FloatKernel::Forward"]
    leaf = sites["FloatKernel::WriteThenDivide"]
    if forward[2:] != [leaf[0], "WriteThenDivide"]:
        raise ValueError("forwarding target changed")
    for name, (caller, method) in CALLS.items():
        entry = "FloatCases::" + name
        token, offset, operand, actual = sites["FloatCases::" + caller]
        if actual != method or not operand.startswith("0A"):
            raise ValueError(name + " missing MemberRef")
        target = "FloatKernel::" + method
        outer = [entry, app, token, offset, operand, kernel, sites[target][0], target]
        inner = [entry, kernel, *forward[:3], kernel, leaf[0], "FloatKernel::WriteThenDivide"]
        for x in INPUTS:
            yield [*outer, "enter"]
            if method == "Forward":
                yield [*inner, "enter"]
                if not (x & 1):
                    yield [entry, kernel, *leaf[:3], kernel, leaf[0], "FloatKernel::WriteThenDivide", "throw"]
                    yield [*inner, "unwind"]
                    yield [*outer, "unwind"]
                    continue
                yield [*inner, "return"]
            yield [*outer, "return"]


def check(work, host, audit, case, values, sites):
    stem = ("audit-" if audit else "plain-") + case
    changed = case == "changed"
    library = "changed/FloatKernel.dll" if changed else "FloatKernel.dll"
    trace = [stem + "-raw.tsv", stem + "-managed.tsv"] if audit else []
    invoke = case == "invoke"
    proc = subprocess.run([host, "--load", library, "FloatCases.dll", case + ".tsv", *trace],
                          cwd=work, capture_output=True, timeout=90)
    (work / (stem + ".log")).write_bytes(proc.stdout + proc.stderr)
    count = len(CALLS) if invoke else 2
    stdout = ["PASS FloatCases::" + name + " 5" for name in (CALLS if invoke else ("Recover",))]
    stdout.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    if proc.returncode != int(not invoke) or proc.stdout.decode("ascii").splitlines() != stdout:
        raise ValueError(stem + " unexpected results, recovery or exit code")
    diagnostics = []
    if not invoke:
        name, caller, status, reason = (("Read", "LocalRead", 3, "invalid linked floating reference") if changed else
                                        (CONTROL, "Unmarked", 5, "unsupported managed reference parameter contract"))
        token, offset = sites["FloatCases::" + caller][:2]
        if not changed:
            offset = "IL_0000"
        for x, y in zip(INPUTS, values[name], strict=True):
            sentinel = 2147483647 if y == -2147483648 else -2147483648
            diagnostics.append(f"FloatCases::{name} input={x} expected={y} actual={sentinel} status={status}")
            diagnostics.append(f"  invoke: 0x{token} {offset}: {reason} [FloatCases.dll!FloatCases.{caller}]")
    if proc.stderr.decode("ascii").splitlines() != diagnostics:
        raise ValueError(stem + " changed rejection location, status or sentinel")
    if audit:
        events = (work / trace[1]).read_text(encoding="ascii").splitlines()
        if [row.split("\t") for row in events] != (list(expected_events(work, sites)) if invoke else []):
            raise ValueError(stem + " changed caller, target, throw site or unwind order")
        if invoke:
            raw = [row.split("\t") for row in (work / trace[0]).read_text(encoding="ascii").splitlines()]
            roots = [r for r in raw if r[4] == "FloatCases::FieldRoots"]
            # Each call takes two field addresses and collects before entering the dependency.
            calls = [r[2] for r in roots if r[2] == "7C" or r[0] == "FloatCases::CollectAndWrite"]
            if calls != ["7C", "7C", "28", "10079", "28"] * len(INPUTS):
                raise ValueError(stem + " missing field roots or intervening GC.Collect")
        if not invoke and (work / trace[0]).stat().st_size:
            raise ValueError(stem + " unexpected dispatch after refusal")


def verify(directory, args):
    for mode in ("Release", "Debug"):
        work = directory / mode
        work.mkdir()
        values = compile_cases(work, mode == "Release")
        sites = {name: data for name, *data in
                 (row.split("\t") for row in (work / "sites.tsv").read_text(encoding="ascii").splitlines())}
        for host, audit in ((args.plain, False), (args.audit, True)):
            for case in ("invoke", "marker", "changed"):
                check(work, host.resolve(strict=True), audit, case, values, sites)
        print(f"PASS {mode} per host: 55 results including 8 caught exceptions, 10 refusals, 10 recovery results")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="Keep generated assemblies, logs and traces under a new path")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-float-borrows-") as temp:
            verify(Path(temp), args)


if __name__ == "__main__":
    main()
