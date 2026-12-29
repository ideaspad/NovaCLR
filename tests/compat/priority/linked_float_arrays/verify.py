"""Verify R4/R8 forwarding, array aliases and writes across an exception unwind."""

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
    "SingleElement": ("SingleElement", "Negate"),
    "DoubleElement": ("DoubleElement", "Negate"),
    "DirectAlias": ("DirectAlias", "Echo"),
    "ForwardedAlias": ("LocalEcho", "Echo"),
    "DistinctIndices": ("DistinctIndices", "Echo"),
    "IndexedOutput": ("IndexedOutput", "Split"),
    "Precision": ("Precision", "Split"),
    "Read": ("LocalRead", "Observe"),
    "LocalMutation": ("LocalRead", "Observe"),
    "DirectCatch": ("DirectCatch", "Forward"),
    "ArrayRoots": ("CollectAndWrite", "Forward"),
    "SingleBounds": ("SingleBounds", "Echo"),
    "DoubleBounds": ("DoubleBounds", "Echo"),
}
CONTROL = "DirectionControl"


def compile_cases(work, optimize):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    flags = [dotnet, dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll",
             "-nologo", "-nostdlib+", "-noconfig", "-warnaserror+", "-langversion:14", "-deterministic+",
             "-optimize+" if optimize else "-optimize-",
             "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll"),
             "-r:" + str(refs / "System.Reflection.Primitives.dll")]
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "ArrayCases.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    (work / "changed").mkdir()
    for filename in ("ArrayKernel.cs", "ChangedDirection.cs", "ArrayCases.cs", "Oracle.cs"):
        shutil.copyfile(HERE / filename, work / filename)
    for source, prefix in (("ArrayKernel.cs", ""), ("ChangedDirection.cs", "changed/")):
        subprocess.run([*flags, "-target:library", "-out:" + prefix + "ArrayKernel.dll", source],
                       cwd=work, check=True, timeout=120)
    subprocess.run([*flags, "-r:ArrayKernel.dll", "-out:ArrayCases.dll", "ArrayCases.cs", "Oracle.cs"],
                   cwd=work, check=True, timeout=120)
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "ArrayCases.dll"], cwd=work, stdout=stream, check=True, timeout=90)
    lines = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    rows = [line.split("\t") for line in lines]
    if ([row[:2] for row in rows] != [["ArrayCases", name] for name in (*CALLS, CONTROL, "Recover")] or
            any(len(row) != 2 + len(INPUTS) for row in rows)):
        raise ValueError("incomplete reference table")
    values = {name: list(map(int, result)) for _, name, *result in rows}
    if (values["SingleElement"] != [0, 1, 3, 2, 1] or values["DoubleElement"] != values["SingleElement"] or
            values["DirectAlias"] != values["ForwardedAlias"] or values["DirectAlias"][:3] != [322, 490, 1498] or
            values["DistinctIndices"][:3] != [1015, 1099, 1603] or values["IndexedOutput"][:3] != [1963, 1105, 2617] or
            values["Precision"][:3] != [20, 21, 27] or values["Read"][:3] != [4, 5, 11] or
            values["LocalMutation"][:3] != [171, 255, 759] or values["ArrayRoots"] != values["DirectCatch"] or
            values["DirectCatch"][:3] != [90, 221, 725] or values["SingleBounds"] != values["DoubleBounds"] or
            values["SingleBounds"] != [318, -31, -31, -17, -31]):
        raise ValueError("alias, rounding, early exception or pre-throw write is not observable")
    for label, methods in (("invoke", CALLS), ("marker", (CONTROL, "Recover")), ("changed", ("Read", "Recover"))):
        selected = [line for line in lines if line.split("\t")[1] in methods]
        (work / (label + ".tsv")).write_text("\n".join(selected) + "\n", encoding="ascii")
    return values


def expected_events(work, sites):
    app, kernel = (hashlib.sha256((work / (name + ".dll")).read_bytes()).hexdigest()
                   for name in ("ArrayCases", "ArrayKernel"))
    forward = sites["ArrayKernel::Forward"]
    leaf = sites["ArrayKernel::WriteThenDivide"]
    if forward[2:] != [leaf[0], "WriteThenDivide"]:
        raise ValueError("forwarding target changed")
    for name, (caller, method) in CALLS.items():
        entry = "ArrayCases::" + name
        token, offset, operand, actual = sites["ArrayCases::" + caller]
        if actual != method or not operand.startswith("0A"):
            raise ValueError(name + " missing MemberRef")
        target = "ArrayKernel::" + method
        outer = [entry, app, token, offset, operand, kernel, sites[target][0], target]
        inner = [entry, kernel, *forward[:3], kernel, leaf[0], "ArrayKernel::WriteThenDivide"]
        for x in INPUTS:
            if name in ("SingleBounds", "DoubleBounds") and x != 0:
                continue
            yield [*outer, "enter"]
            if method == "Forward":
                yield [*inner, "enter"]
                if not (x & 1):
                    yield [entry, kernel, *leaf[:3], kernel, leaf[0], "ArrayKernel::WriteThenDivide", "throw"]
                    yield [*inner, "unwind"]
                    yield [*outer, "unwind"]
                    continue
                yield [*inner, "return"]
            yield [*outer, "return"]


def check_roots(work, sites, raw):
    records = [row.split("\t") for row in (work / "roots.tsv").read_text(encoding="ascii").splitlines()]
    elements = [(int(offset[3:], 16), kind) for op, offset, kind in records if op == "ldelema"]
    if [kind for _, kind in elements] != ["System.Single", "System.Double"] or len(records) != 4:
        raise ValueError("expected two direct array element addresses")
    root, relay = "ArrayCases::ArrayRoots", "ArrayCases::CollectAndWrite"
    root_token = sites[root][0]
    token, offset, operand, _ = sites[relay]
    calls = {name: (at, target) for name, at, target in records if name != "ldelema"}
    entry, local = calls[relay]
    gc, collect = calls["GC::Collect"]
    if (not elements[0][0] < elements[1][0] < int(entry[3:], 16) or token != local or
            int(gc[3:], 16) >= int(offset[3:], 16) or not collect.startswith("0A")):
        raise ValueError("array addresses or collection out of order")
    expected = []
    for x in INPUTS:
        expected.extend([
            [root, entry, "28", local, root, root_token],
            [relay, gc, "28", collect, root, token],
            [relay, gc, "10079", "00000000", root, token],
            [relay, offset, "28", operand, root, token],
            ["ArrayKernel::Forward", offset, "20000" if x & 1 else "20001",
             sites["ArrayKernel::Forward"][0], root, token],
        ])
    if [row for row in raw if row[4] == root] != expected:
        raise ValueError("missing array relay, collection or linked dispatch")


def check(work, host, audit, case, values, sites):
    stem = ("audit-" if audit else "plain-") + case
    changed = case == "changed"
    library = "changed/ArrayKernel.dll" if changed else "ArrayKernel.dll"
    trace = [stem + "-raw.tsv", stem + "-managed.tsv"] if audit else []
    invoke = case == "invoke"
    proc = subprocess.run([host, "--load", library, "ArrayCases.dll", case + ".tsv", *trace],
                          cwd=work, capture_output=True, timeout=90)
    (work / (stem + ".log")).write_bytes(proc.stdout + proc.stderr)
    count = len(CALLS) if invoke else 2
    stdout = ["PASS ArrayCases::" + name + " 5" for name in (CALLS if invoke else ("Recover",))]
    stdout.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    if proc.returncode != int(not invoke) or proc.stdout.decode("ascii").splitlines() != stdout:
        raise ValueError(stem + " unexpected results, recovery or exit code")
    diagnostics = []
    if not invoke:
        name, caller, status, reason = (("Read", "LocalRead", 3, "invalid linked floating reference") if changed else
                                        (CONTROL, "Unmarked", 5, "unsupported managed reference parameter contract"))
        token, offset = sites["ArrayCases::" + caller][:2]
        if not changed:
            offset = "IL_0000"
        for x, y in zip(INPUTS, values[name], strict=True):
            sentinel = 2147483647 if y == -2147483648 else -2147483648
            diagnostics.append(f"ArrayCases::{name} input={x} expected={y} actual={sentinel} status={status}")
            diagnostics.append(f"  invoke: 0x{token} {offset}: {reason} [ArrayCases.dll!ArrayCases.{caller}]")
    if proc.stderr.decode("ascii").splitlines() != diagnostics:
        raise ValueError(stem + " changed rejection location, status or sentinel")
    if audit:
        events = (work / trace[1]).read_text(encoding="ascii").splitlines()
        if [row.split("\t") for row in events] != (list(expected_events(work, sites)) if invoke else []):
            raise ValueError(stem + " changed caller, target, throw site or unwind order")
        if invoke:
            raw = [row.split("\t") for row in (work / trace[0]).read_text(encoding="ascii").splitlines()]
            check_roots(work, sites, raw)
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
        print(f"PASS {mode} per host: 65 results including 12 caught exceptions, 10 refusals, 10 recovery results")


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
        with tempfile.TemporaryDirectory(prefix="novaclr-float-arrays-") as temp:
            verify(Path(temp), args)


if __name__ == "__main__":
    main()
