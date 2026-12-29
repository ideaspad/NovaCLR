"""Find the first differing length in two sparse Int32 Sum input families.

In x64 Developer PowerShell, build sum_entry.cpp against the same Release
novaclr.lib as the two hosts, with /I src /EHsc /MD /std:c++17. Run
sum_threshold.py --hosts HOSTS --runtime FX --out NEW --entry EXE --width 8
using the default .NET 10.0.14 Vector<int>.Count measured by sum_cases.py.
The default and portable gates retain sum_cases.py exit semantics. A missing
or unaccelerated hardware reference is an error, never a parity result.
"""
import argparse
import csv
import json
from pathlib import Path

from migration import require
from sum_cases import INPUTS, PROBES, WIDTHS, caller, digest, run, verify


def sweep(width):
    methods = {}
    for kind in ("Array", "List"):
        for length in range(4 * width + 1):
            for family, step, lane in (("Cancel", 1, width + 1), ("Overflow", -1, width)):
                name = f"{kind}{family}{length}"
                if kind == "Array":
                    setup = [f"var a = new int[{length}];"]
                else:
                    setup = ["var a = new System.Collections.Generic.List<int>();",
                             f"for (int i = 0; i < {length}; ++i) a.Add(0);"]
                # Shorter cases are prefixes of the very same sparse input.
                for i, value in ((0, "x"), (1, step), (lane, -step)):
                    if i < length:
                        setup.append(f"a[{i}] = {value};")
                body = "\n        ".join(setup)
                methods[name] = f"""
    public static int {name}(int x)
    {{
        {body}
        try {{ return Enumerable.Sum(a); }}
        catch (OverflowException e) {{ return e.HResult; }}
    }}"""
    return caller(methods)


def entry(out, runtime, executable, names, hashes):
    # Take the actual call operand from every audited method, not a fixture token.
    tokens = set()
    for label in ("default", "portable"):
        with (out / (label + ".dispatch.tsv")).open(encoding="ascii") as stream:
            for site, _, opcode, operand, root, _ in csv.reader(stream, delimiter="\t"):
                if opcode == "28" and site == root and site in names:
                    tokens.add(operand)
    require(len(tokens) == 1, "expected a common MemberRef for all sources")
    token = tokens.pop()
    dll = out / "caller/bin/Release/net10.0/SumProbe.dll"
    images = [dll, runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll",
              runtime / "System.Linq.dll"]
    require(all(digest(path) == hashes[path.name] for path in images), "declaration input drift")
    result = run(out, "entry", [executable, token, *images])
    require(result.returncode == 0, result.stderr.decode("utf8", errors="replace"))
    print(result.stdout.decode("ascii").strip())
    return token


def first_differences(out, width):
    with (out / "comparison.tsv").open(encoding="ascii") as stream:
        results = {(r["method"], int(r["input"])): tuple(int(r[k]) for k in
                   ("dotnet_default", "dotnet_portable", "novaclr"))
                   for r in csv.DictReader(stream, delimiter="\t")}
    first = {}
    for kind in ("Array", "List"):
        for family in ("Cancel", "Overflow"):
            prefix = kind + family
            for length in range(4 * width + 1):
                for x in INPUTS:
                    hw, sw, nova = results[prefix + str(length), x]
                    if hw != sw:
                        first.setdefault(prefix, dict(length=length, input=x, hardware=hw,
                                                       software=sw, nova=nova))
    return first


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "entry", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--width", type=int, choices=WIDTHS, required=True)
    parser.add_argument("--gate", choices=("default", "portable"), default="default")
    opts = parser.parse_args()
    out, hosts, runtime = (p.resolve() for p in (opts.out, opts.hosts, opts.runtime))
    code, methods = sweep(opts.width)
    status = verify(out, runtime, hosts, code, methods, opts.gate)
    summary = json.loads((out / "summary.json").read_text(encoding="utf8"))
    require(summary["vectors"]["default"] == {"Accelerated": 1, "Width": opts.width},
            "rerun using the accelerated width from summary.json")
    sites = {"SumCases::" + n for n in methods if n not in PROBES}
    token = entry(out, runtime, opts.entry.resolve(), sites, summary["sha256"])
    first = first_differences(out, opts.width)
    evidence = dict(member_ref=token, first=first, width=opts.width, entry_sha256=digest(opts.entry))
    (out / "threshold.json").write_text(json.dumps(evidence, indent=2), encoding="utf8")
    print(json.dumps(first))
    return status


if __name__ == "__main__":
    raise SystemExit(main())
