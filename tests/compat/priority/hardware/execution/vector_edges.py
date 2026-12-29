"""Check the portable fixed-width vector edge cases against .NET 10.0.14."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import tempfile

from verify import HERE, INPUTS, capture, require


OWNER = "VectorEdgeCases::"
# Five invocations per entry. A thrown division skips ToScalar; an invalid
# element access reads ParamName and compares it with "index" in the handler.
CALLS = {
    "AbsFloat": 25, "AbsInteger": 15, "DivideLong": 18, "DivideOverflow": 19,
    "DivideSmall": 20, "DivideZero": 19, "DotDouble": 30, "DotSingle": 30,
    "InvalidRead": 16, "InvalidWrite": 18, "MaxNaN": 30, "MaxZero": 30,
    "MinNaN": 30, "MinZero": 30, "Narrow": 25, "ShiftByte": 15, "ShiftLong": 15,
    "ShiftShort": 15, "ShiftUInt": 15, "Shuffle": 20, "SumDouble": 15, "SumSingle": 15,
    "SumZero": 20, "Widen": 25,
}


def check_trace(path):
    counts = Counter()
    sites = {}
    methods = {}
    for row in path.read_text(encoding="ascii").splitlines():
        caller, location, opcode, token, entry, method = row.split("\t")
        require(caller == entry and entry.startswith(OWNER), row)
        require(re.fullmatch("06[0-9A-F]{6}", method) and methods.setdefault(entry, method) == method, row)
        require(re.fullmatch("IL_[0-9A-F]+", location) and opcode in ("28", "6F"), row)
        require(re.fullmatch("(0A|2B)[0-9A-F]{6}", token), row)
        require(sites.setdefault((entry, location), (opcode, token)) == (opcode, token), row)
        counts[entry[len(OWNER):]] += 1
    require(counts == CALLS and len(set(methods.values())) == len(CALLS), counts)


def verify(options):
    output = options.output.resolve() if options.output else Path(tempfile.mkdtemp(prefix="vector-edges-"))
    if options.output:
        output.mkdir(parents=True)
    print("Vector edge evidence", output, flush=True)
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           {"PLATFORM", "LIB", "DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC"}}
    framework = runpy.run_path(str(HERE.parents[1] / "literals/verify.py"))["framework"]
    dependencies = framework(options.runtime)
    loads = [part for image in dependencies for part in ("--load", image)]
    native = options.native.resolve(strict=True)
    plain = options.plain.resolve(strict=True)
    require(native.read_bytes() != plain.read_bytes(), "distinct hosts required")
    capture(output, "build", ["dotnet", "build", HERE / "IsaExecution.csproj",
                              "-c", "Release", "--artifacts-path", output, "-m:1",
                              "-p:VectorEdges=true", "-p:NuGetAudit=false", "--nologo"], env)
    dll = output / "bin/IsaExecution/release/IsaExecution.dll"
    rows = capture(output, "reference", ["dotnet", "--fx-version", "10.0.14", dll],
                   dict(env, DOTNET_EnableHWIntrinsic="0")).decode("ascii").splitlines()
    require(len(rows) == len(CALLS), "incomplete reference")
    expected = []
    for row, key in zip(rows, sorted(CALLS)):
        owner, name, *values = row.split("\t")
        require(owner + "::" + name == OWNER + key and len(values) == len(INPUTS), row)
        require(all(-(1 << 31) <= int(value) < (1 << 31) for value in values), row)
        require(len(set(values)) > 1, "constant reference output: " + name)
        expected.append(f"PASS {OWNER}{name} {len(INPUTS)}")
    total = len(rows) * len(INPUTS)
    expected.append(f"NovaCLR priority methods={len(rows)} rows={total} exceptions=0")
    table, trace = output / "reference.out", output / "raw.tsv"
    for label, args in (("plain", [plain, *loads, dll, table]), ("traced", [native, *loads, dll, table, trace])):
        require(capture(output, label, args, env).decode("ascii").splitlines() == expected, label)
    check_trace(trace)
    hashes = {name: hashlib.sha256(path.read_bytes()).hexdigest()
              for name, path in (("plain", plain), ("traced", native), ("dll", dll),
                                 ("cases", table), ("trace", trace))}
    hashes.update((p.name, hashlib.sha256(p.read_bytes()).hexdigest()) for p in dependencies)
    result = {"entries": len(rows), "rows": total, "calls": sum(CALLS.values()), "sha256": hashes}
    report = json.dumps(result, indent=2, sort_keys=True) + "\n"
    (output / "summary.json").write_bytes(report.encode("ascii"))
    print(report)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("native", "plain"):
        parser.add_argument("--" + flag, required=True, type=Path)
    parser.add_argument("--runtime", type=Path, help="directory with pinned .NET 10.0.14 implementation DLLs")
    parser.add_argument("--output", type=Path)
    verify(parser.parse_args())
