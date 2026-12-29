"""C# 14 integer borrows. Give --plain and --audit hosts, plus a fresh --output directory."""

import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess


HERE = Path(__file__).resolve().parent
TYPES = ("Byte", "Int16", "Int64", "IntPtr", "SByte", "UInt16", "UInt64", "UIntPtr")
METHODS = ("Extension", "Lambda", "Alias", "Multicast", "Captured", "StopAndRecover")
CONTROL = "DirectionControl"


def compile_cases(work, debug):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "IntegerBorrow.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    source = (HERE / "WordBorrow.cs").read_text(encoding="utf8")
    shutil.copyfile(HERE / "Oracle.cs", work / "Oracle.cs")
    for name in TYPES:
        concrete = source.replace("WordBorrow", name + "Borrow").replace("System.Int16", "System." + name)
        (work / (name + "Borrow.cs")).write_text(concrete, encoding="utf8")
    subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-warnaserror+",
                    "-deterministic+", "-langversion:14",
                    *(["-optimize-", "-debug:portable"] if debug else ["-optimize+"]),
                    "-out:IntegerBorrow.dll", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                    *sorted(p.name for p in work.glob("*.cs"))], cwd=work, timeout=120, check=True)
    dll = work / "IntegerBorrow.dll"
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, dll], cwd=work, stdout=stream, timeout=60, check=True)
    lines = (work / "oracle.tsv").read_text(encoding="utf8").splitlines()
    expected = [(name + "Borrow", method) for name in TYPES for method in (*METHODS, CONTROL)]
    if [tuple(line.split("\t")[:2]) for line in lines] != expected or any(len(line.split("\t")) != 7 for line in lines):
        raise ValueError("incomplete reference matrix")
    return dll, lines


def check_trace(raw, managed, accepted):
    with raw.open(encoding="utf8", newline="") as stream:
        events = list(csv.reader(stream, delimiter="\t"))
    if not events or any(len(row) != 6 or row[4] not in accepted for row in events):
        raise ValueError("missing events or rejected caller began execution")
    if managed.stat().st_size:
        raise ValueError("unexpected cross-image execution")
    rows = (raw.parent / "sites.tsv").read_text(encoding="ascii").splitlines()
    tokens = dict(row.split("\t", 1) for row in rows)
    if len(rows) != len(TYPES) or set(tokens) != {name + "Borrow" for name in TYPES}:
        raise ValueError("incomplete declaration table")
    for entry in accepted:
        owner, method = entry.split("::")
        offset, invoke, forward, step, field = tokens[owner].split("\t")
        calls = [row for row in events if row[4] == entry]
        if method == "Extension":
            if len(calls) != 5 or any(r[0] != entry or r[2:4] != ["28", offset] for r in calls):
                raise ValueError(entry + " wrong extension call")
            continue
        source = owner + "::Forward" if method == "Captured" else entry
        times = 10 if method == "StopAndRecover" else 5
        virtual = [r for r in calls if r[2] == "6F"]
        if len(virtual) != times or any(r[0] != source or r[3] != invoke for r in virtual):
            raise ValueError(entry + " wrong Invoke dispatch")
        if method == "Captured" and any(r[5] != forward for r in virtual):
            raise ValueError(entry + " wrong forwarding body")
        stores = [r for r in calls if r[2] == "7D" and r[3] == field]
        count = 5 if method in ("Multicast", "StopAndRecover") else 0
        if len(stores) != count or any(r[5] != step for r in stores):
            raise ValueError(entry + " wrong counter updates")


def execute(host, label, dll, lines, negative, audit):
    work = dll.parent
    suffix = "direction" if negative else "invoke"
    stem = label + "-" + suffix
    cases = work / (stem + ".tsv")
    expected = []
    for line in lines:
        owner, name = line.split("\t")[:2]
        if name == CONTROL:
            if negative:
                expected.append(line)
                expected.append(next(x for x in lines if x.startswith(owner + "\tLambda\t")))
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
        headers = [f"{key} input={x} expected=9 actual=-2147483648 status=5"
                   for key in controls for x in inputs]
        if errors[::2] != headers or len(errors) != 2 * len(headers):
            raise ValueError(stem + " status, argument order or sentinel changed")
        for key, line in zip(headers, errors[1::2], strict=True):
            owner = key.split("::")[0]
            if not line.endswith(" IL_0000: unsupported managed reference parameter contract "
                                 f"[IntegerBorrow.dll!{owner}.InOnly]"):
                raise ValueError("unexpected rejection " + line)
    elif errors:
        raise ValueError(stem + " unexpected diagnostics")
    if audit:
        check_trace(raw, managed, accepted)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True)
    for mode in ("Release", "Debug"):
        work = output / mode
        work.mkdir()
        dll, lines = compile_cases(work, mode == "Debug")
        for label, host in (("plain", args.plain), ("audit", args.audit)):
            for negative in (False, True):
                execute(host.resolve(strict=True), label, dll, lines, negative, label == "audit")
        print(f"PASS {mode} per host: {5 * len(TYPES) * len(METHODS)} results, "
              f"{5 * len(TYPES)} rejected, {5 * len(TYPES)} recovered")


if __name__ == "__main__":
    main()
