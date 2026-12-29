"""Check C# 14 generic integer borrows with ordinary and audit hosts."""

import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
TYPES = ("Byte", "Int16", "Int32", "Int64", "IntPtr", "SByte", "UInt16", "UInt64", "UIntPtr")
CONTROL = "DirectionControl"
METHODS = ("Replace", "Exchange", "Take", "Copy", "Relay", "ThroughLambda",
           "Alias", "Resume", CONTROL, "ReadOnly", "Property")
WIDTHS = ("Narrow", "Wide")


def compile_cases(work, debug):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "GenericBorrow.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    source = (HERE / "WordCases.cs").read_text(encoding="utf8")
    shutil.copyfile(HERE / "Oracle.cs", work / "Oracle.cs")
    shutil.copyfile(HERE / "BorrowExtensions.cs", work / "BorrowExtensions.cs")
    for name in TYPES:
        concrete = source.replace("WordCases", name + "Cases").replace("System.Int16", "System." + name)
        (work / (name + "Cases.cs")).write_text(concrete, encoding="utf8")
    subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-warnaserror+",
                    "-deterministic+", "-langversion:14",
                    *(["-optimize-", "-debug:portable"] if debug else ["-optimize+"]),
                    "-out:GenericBorrow.dll", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                    *sorted(p.name for p in work.glob("*.cs"))], cwd=work, timeout=120, check=True)
    dll = work / "GenericBorrow.dll"
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, dll], cwd=work, stdout=stream, timeout=60, check=True)
    lines = (work / "oracle.tsv").read_text(encoding="utf8").splitlines()
    expected = [(name + "Cases", method) for name in TYPES for method in METHODS]
    expected.extend(("WidthCases", method) for method in WIDTHS)
    if [tuple(line.split("\t")[:2]) for line in lines] != expected or any(len(line.split("\t")) != 7 for line in lines):
        raise ValueError("incomplete reference matrix")
    return dll, lines



def check_audit(entry, calls, sites):
    owner, name = entry.split("::")
    if not calls or any(row[5] != sites[entry][0] for row in calls if row[0] == entry):
        raise ValueError(entry + " missing trace or wrong entry token")
    generic = [row for row in calls if row[2] == "28" and row[3].startswith("2B")]
    direct = [row for row in generic if row[0] == entry]
    count = {"Resume": 2, "Narrow": 4, "Wide": 2}.get(name, 1)
    if len(direct) != 5 * count or len({row[3] for row in direct}) != count:
        raise ValueError(entry + " missing distinct MethodSpec calls")
    relay = [row for row in generic if row[0] == "BorrowExtensions::Relay"]
    if name in ("ThroughLambda", "Relay", "Alias", *WIDTHS):
        if len(relay) != 5 * count:
            raise ValueError(entry + " missing nested Replace")
    if name == "ThroughLambda":
        token = sites[owner + "::Invoke"][0]
        invoke = [row for row in calls if row[0] == entry and row[2:4] == ["6F", token]]
        forward = [row for row in generic if row[0].startswith(owner + "+<>c::<ThroughLambda>")]
        if len(invoke) != 5 or len(forward) != 5:
            raise ValueError(entry + " missing delegate or lambda dispatch")
    if name == "Resume":
        nested = [row for row in generic if row[0] == "BorrowExtensions::ExchangeAndThrow"]
        if len(nested) != 5:
            raise ValueError(entry + " missing exchange before exception")


def execute(host, label, dll, lines, negative, audit):
    work = dll.parent
    with (work / "sites.tsv").open(encoding="utf8", newline="") as stream:
        sites = {key: (token, site) for key, token, site in csv.reader(stream, delimiter="\t")}
    suffix = "direction" if negative else "invoke"
    stem = label + "-" + suffix
    cases = work / (stem + ".tsv")
    expected = []
    for line in lines:
        owner, name = line.split("\t")[:2]
        if name == CONTROL:
            if negative:
                expected.append(line)
                expected.append(next(x for x in lines if x.startswith(owner + "\tThroughLambda\t")))
        elif not negative:
            expected.append(line)
    cases.write_text("\n".join(expected) + "\n", encoding="ascii")
    raw, managed = work / (stem + "-raw.tsv"), work / (stem + "-managed.tsv")
    proc = subprocess.run([host, dll, cases, *([raw, managed] if audit else [])],
                          cwd=work, capture_output=True, timeout=90)
    (work / (stem + ".log")).write_bytes(proc.stdout + proc.stderr)
    keys = ["::".join(row.split("\t")[:2]) for row in expected]
    accepted = [key for key in keys if not key.endswith("::" + CONTROL)]
    stdout = ["PASS " + key + " 5" for key in accepted]
    stdout.append(f"NovaCLR priority methods={len(expected)} rows={len(expected) * 5} exceptions=0")
    if proc.returncode != int(negative) or proc.stdout.decode("ascii").splitlines() != stdout:
        raise ValueError(stem + " result mismatch")
    errors = proc.stderr.decode("ascii").splitlines()
    if negative:
        controls = [key for key in keys if key.endswith("::" + CONTROL)]
        inputs = [0, 1, -1, -2147483648, 2147483647]
        headers = [f"{key} input={x} expected=0 actual=-2147483648 status=5"
                   for key in controls for x in inputs]
        if errors[::2] != headers or len(errors) != 2 * len(headers):
            raise ValueError(stem + " status, argument order or sentinel changed")
        diagnostics = [
            f"  invoke: 0x{sites[key][0]} {sites[key][1]}: unsupported managed reference parameter contract "
            f"[GenericBorrow.dll!{key.replace('::', '.')}]"
            for key in controls for _ in inputs
        ]
        if errors[1::2] != diagnostics:
            raise ValueError(stem + " direction rejection changed")
    elif errors:
        raise ValueError(stem + " unexpected diagnostics")
    if audit:
        with raw.open(encoding="utf8", newline="") as stream:
            events = list(csv.reader(stream, delimiter="\t"))
        if not events or any(len(row) != 6 or row[4] not in accepted for row in events):
            raise ValueError(stem + " missing events or control began execution")
        for entry in accepted:
            calls = [row for row in events if row[4] == entry]
            check_audit(entry, calls, sites)


def verify(output, args):
    for mode in ("Release", "Debug"):
        work = output / mode
        work.mkdir()
        dll, lines = compile_cases(work, mode == "Debug")
        for label, host in (("plain", args.plain), ("audit", args.audit)):
            for negative in (False, True):
                execute(host.resolve(strict=True), label, dll, lines, negative, label == "audit")
        print(f"PASS {mode} per host: {5 * (len(TYPES) * (len(METHODS) - 1) + len(WIDTHS))} results, "
              f"{5 * len(TYPES)} rejected, {5 * len(TYPES)} recovered")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="Keep generated inputs and traces in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-generic-borrows-") as temp:
            verify(Path(temp), args)


if __name__ == "__main__":
    main()
