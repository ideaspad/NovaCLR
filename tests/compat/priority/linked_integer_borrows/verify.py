"""Exercise typed integer references across an explicitly loaded application DLL."""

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
METHODS = ("Replace", "Property", "Alias", "ThroughLambda", "ThroughCaller", "Resume")
LOCAL = ("Direct", "Lambda", "TwoClosures")
CONTROL = "DirectionControl"


def compile_cases(work, debug, sources):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "LinkedBorrow.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    flags = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-warnaserror+", "-deterministic+",
             "-langversion:14", *(["-optimize-", "-debug:portable"] if debug else ["-optimize+"]),
             *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    modules = ("BorrowExtensions.cs", "ExchangeBridge.cs")
    shutil.copyfile(sources / modules[0], work / modules[0])
    shutil.copyfile(HERE / modules[1], work / modules[1])
    subprocess.run([*flags, "-target:library", "-out:BorrowLib.dll", *modules], cwd=work, timeout=120, check=True)
    different = work / "different"
    different.mkdir()
    (different / "Version.cs").write_text('[assembly: System.Reflection.AssemblyVersion("1.0.0.0")]\n',
                                           encoding="ascii")
    subprocess.run([*flags, "-target:library", "-out:different/BorrowLib.dll", *modules, "different/Version.cs"],
                   cwd=work, timeout=120, check=True)
    for name in ("Oracle.cs", "LocalBridge.cs"):
        shutil.copyfile(HERE / name, work / name)
    template = (HERE / "WordCases.cs").read_text(encoding="utf8")
    for name in TYPES:
        source = template.replace("WordCases", name + "Cases").replace("System.UInt32", "System." + name)
        (work / (name + "Cases.cs")).write_text(source, encoding="utf8")
    subprocess.run([*flags, "-r:BorrowLib.dll", "-out:LinkedBorrow.dll",
                    *sorted(p.name for p in work.glob("*.cs") if p.name not in modules)],
                   cwd=work, timeout=120, check=True)
    with (work / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "LinkedBorrow.dll"], cwd=work, stdout=stream, timeout=90, check=True)
    lines = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    expected = [(name + "Cases", m) for name in TYPES for m in (*METHODS, CONTROL)]
    expected.extend(("LocalCases", m) for m in LOCAL)
    actual = [tuple(row.split("\t")[:2]) for row in lines]
    if sorted(expected) != sorted(actual) or any(len(row.split("\t")) != 7 for row in lines):
        raise ValueError("incomplete reference matrix")
    return lines


def key(line):
    return "::".join(line.split("\t")[:2])


def trace_result(work, stem, sites, accepted):
    app = hashlib.sha256((work / "LinkedBorrow.dll").read_bytes()).hexdigest()
    lib = hashlib.sha256((work / "BorrowLib.dll").read_bytes()).hexdigest()
    with (work / (stem + "-raw.tsv")).open(encoding="ascii", newline="") as f:
        raw = list(csv.reader(f, delimiter="\t"))
    with (work / (stem + "-managed.tsv")).open(encoding="ascii", newline="") as f:
        managed = list(csv.reader(f, delimiter="\t"))
    if any(len(e) != 6 or e[4] not in accepted for e in raw):
        raise ValueError(stem + " unexpected raw trace")
    if any(len(e) != 9 or e[0] not in accepted for e in managed):
        raise ValueError(stem + " unexpected managed trace")
    def direct(m):
        return [(m, "enter"), (m, "return")]

    relay = [("Relay", "enter"), *direct("Replace"), ("Relay", "return")]
    sequence = {
        "Replace": direct("Replace") + direct("Copy") + direct("Take"),
        "Property": direct("get_EmptySlot"),
        "ThroughLambda": direct("get_EmptySlot") + relay,
        "Alias": relay + direct("Observe"),
        "ThroughCaller": relay,
        "Resume": [("ExchangeAndDivide", "enter"), *direct("Exchange"),
                   ("ExchangeAndDivide", "throw"), ("ExchangeAndDivide", "unwind"), *direct("Take")],
        "Direct": [], "Lambda": [], "TwoClosures": relay * 2,
    }
    for entry in accepted:
        owner, name = entry.split("::")
        rows = [e for e in managed if e[0] == entry]
        if [(e[7].split("::")[1], e[8]) for e in rows] != sequence[name] * 5:
            raise ValueError(entry + " changed call or exception sequence")
        invoke = [r for r in raw if r[4] == entry and r[0] == entry and r[2] == "6F"]
        if name in ("ThroughLambda", "Lambda") and (
                len(invoke) != 5 or any(r[3] != sites[owner + "::Invoke"] for r in invoke)):
            raise ValueError(entry + " missing delegate dispatch")
        for _, source, caller, offset, operand, target, callee, method, event in rows:
            if target != lib or sites[method] != callee:
                raise ValueError(entry + " changed target module or MethodDef")
            expected = sites[entry]
            if event == "throw":
                if (source, caller, operand) != (lib, callee, "00000000"):
                    raise ValueError(entry + " wrong exception origin")
                continue
            if not operand.startswith("2B"):
                raise ValueError(entry + " missing MethodSpec")
            nested = method == "BorrowExtensions::Exchange" or (
                method == "BorrowExtensions::Replace" and name != "Replace")
            if nested:
                expected = sites["ExchangeBridge::ExchangeAndDivide" if name == "Resume" else "BorrowExtensions::Relay"]
            elif name in ("ThroughCaller", "TwoClosures"):
                expected = sites["LocalBridge::Forward"]
            elif name == "ThroughLambda" and method == "BorrowExtensions::Relay":
                if not any(r[4] == entry and r[0].startswith(owner + "+<>c::<ThroughLambda>") and
                           r[1:4] == [offset, "28", operand] and r[5] == caller for r in raw):
                    raise ValueError(entry + " missing forwarding lambda")
                expected = caller
            if (source, caller) != (lib if nested else app, expected):
                raise ValueError(entry + " changed caller image or MethodDef")


def execute(host, label, work, lines, case):
    stem = label + "-" + case
    with (work / "sites.tsv").open(encoding="ascii", newline="") as f:
        sites = dict(csv.reader(f, delimiter="\t"))
    index = {key(row): row for row in lines}
    if case == "invoke":
        selected = [row for row in lines if not key(row).endswith("::" + CONTROL)]
    elif case == "direction":
        selected = [index[t + "Cases::" + m] for t in TYPES for m in (CONTROL, "ThroughLambda")]
    else:
        selected = [index["ByteCases::Property"], index["LocalCases::Direct"]]
    cases = work / (stem + ".tsv")
    cases.write_text("\n".join(selected) + "\n", encoding="ascii")
    dependency = work / ("different" if case == "version" else ".") / "BorrowLib.dll"
    load = [] if case == "missing" else ["--load", dependency]
    trace = [work / (stem + "-raw.tsv"), work / (stem + "-managed.tsv")] if label == "audit" else []
    proc = subprocess.run([host, *load, work / "LinkedBorrow.dll", cases, *trace],
                          cwd=work, capture_output=True, timeout=120)
    (work / (stem + ".log")).write_bytes(proc.stdout + proc.stderr)
    controls = selected[::2] if case != "invoke" else []
    accepted = [key(row) for row in selected if row not in controls]
    stdout = ["PASS " + entry + " 5" for entry in accepted]
    stdout.append(f"NovaCLR priority methods={len(selected)} rows={len(selected) * 5} exceptions=0")
    if proc.returncode != int(bool(controls)) or proc.stdout.decode("ascii").splitlines() != stdout:
        raise ValueError(stem + " results or exit code changed")
    diagnostics = []
    reason = "unsupported closed dependency signature" if case == "direction" else "unsupported call reference"
    for line in controls:
        entry = key(line)
        for x, y in zip((0, 1, -1, -2147483648, 2147483647), map(int, line.split("\t")[2:]), strict=True):
            sentinel = 2147483647 if y == -2147483648 else -2147483648
            diagnostics.append(f"{entry} input={x} expected={y} actual={sentinel} status=5")
            diagnostics.append(f"  invoke: 0x{sites[entry]} {sites[entry + '@site']}: {reason} "
                               f"[LinkedBorrow.dll!{entry.replace('::', '.')}]")
    if proc.stderr.decode("ascii").splitlines() != diagnostics:
        raise ValueError(stem + " changed token, offset, marker contract, status or sentinel")
    if trace:
        trace_result(work, stem, sites, accepted)


def verify(output, args):
    for mode in ("Release", "Debug"):
        work = output / mode
        work.mkdir()
        lines = compile_cases(work, mode == "Debug", args.sources.resolve(strict=True))
        for label, host in (("plain", args.plain), ("audit", args.audit)):
            for case in ("invoke", "direction", "missing", "version"):
                execute(host.resolve(strict=True), label, work, lines, case)
        count = 5 * (len(METHODS) * len(TYPES) + len(LOCAL))
        print(f"PASS {mode} per host: {count} results, {5 * len(TYPES)} direction controls, "
              f"10 dependency controls, {5 * (len(TYPES) + 2)} recovered")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--sources", type=Path, default=HERE.parent / "generic_borrows")
    parser.add_argument("--output", type=Path, help="Keep generated inputs and traces in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-linked-integer-borrows-") as temp:
            verify(Path(temp), args)


if __name__ == "__main__":
    main()
