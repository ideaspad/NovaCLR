"""Compare Half.Create dependencies, retry and ambiguity across 38 caller shapes.

Use x64 Developer PowerShell to build half_dependencies.cpp against the
static library with /std:c++17 /MD /O2 /utf-8 /W4 /WX /EHsc and the
docs/contracts include path. Each run needs a new output directory.

python -B half_dependencies.py --out REF --reference-only
python -B half_dependencies.py --out RUN --replay REF --host ./half_dependencies.exe

Use --baseline only with the pre-migration host. The Microsoft reference
process records successful results. Missing and ambiguous module behavior
is checked separately against the NovaCLR host contract.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import shutil
import subprocess

from half_destination import RUNTIME, sha
from sum_il import PATCH, SDK, check_files


KINDS = ["char", "sbyte", "byte", "short", "ushort", "int", "uint", "long", "ulong", "float", "double"]
MODES = ["Checked", "Saturating", "Truncating"]
MIGRATED = {kind + mode for kind in ("int", "float") for mode in MODES}
METHODS = {kind + mode: f"BitConverter.HalfToUInt16Bits(Half.Create{mode}(({kind})x))"
           for kind in KINDS for mode in MODES}
METHODS.update(DirectInt="BitConverter.HalfToUInt16Bits((Half)x)",
               DirectSingle="BitConverter.HalfToUInt16Bits((Half)(float)x)",
               Bits="BitConverter.HalfToUInt16Bits(BitConverter.UInt16BitsToHalf((ushort)x))",
               ConvertInt="Half.ConvertToInteger<int>((Half)x)",
               ConvertNative="Half.ConvertToIntegerNative<int>((Half)x)")
INPUTS = (0, 1, -1, 65520, -2147483648, 2147483647)
FILES = {"HalfNeighbors.cs", "HalfNeighbors.dll", "oracle.tsv"}
SENTINEL = -971993


def source():
    lines = ["using System;", "public static class HalfNeighbors", "{"]
    lines += [f"    public static int {name}(int x) => {body};" for name, body in METHODS.items()]
    lines += ["    public static void Main()", "    {",
              "        foreach (int x in new int[] {0, 1, -1, 65520, int.MinValue, int.MaxValue})", "        {"]
    lines += [f'            Console.WriteLine($"{name}\\t{{x}}\\t{{{name}(x)}}");' for name in METHODS]
    lines += ["        }", "    }", "}"]
    return ("\n".join(lines) + "\n").replace("\n", "\r\n").encode("ascii")


def reference(dotnet, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "HalfNeighbors.cs").write_bytes(source())
    (out / "HalfNeighbors.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:HalfNeighbors.dll",
                    *["-r:" + str(path) for path in sorted(refs.glob("*.dll"))], "HalfNeighbors.cs"],
                   cwd=out, check=True, timeout=300)
    with (out / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "HalfNeighbors.dll"], cwd=out, stdout=stream, check=True, timeout=180)
    hashes = {name: sha(out / name) for name in sorted(FILES)}
    (out / "inputs.json").write_text(json.dumps(hashes, indent=2), encoding="ascii")


def oracle(data):
    hashes = json.loads((data / "inputs.json").read_bytes())
    if set(hashes) != FILES or (data / "HalfNeighbors.cs").read_bytes() != source():
        raise ValueError("wrong reference source or file list")
    check_files(data, hashes)
    expected = {}
    with (data / "oracle.tsv").open(encoding="ascii") as stream:
        for name, x, value in csv.reader(stream, delimiter="\t"):
            key = name, int(x)
            if key in expected or name not in METHODS or key[1] not in INPUTS:
                raise ValueError(f"wrong or duplicate oracle row {key}")
            expected[key] = int(value)
    if len(expected) != 38 * 6:
        raise ValueError("incomplete Half neighbor oracle")
    return hashes, expected


def validate(report, expected, baseline):
    pending = {(rev, dup, phase, name, x)
               for rev in (0, 1) for dup in (0, 1)
               for phase in ("missing", "core" if rev else "runtime", "both",
                             "duplicate-core" if dup else "duplicate-runtime")
               for name, x in expected}
    counts = Counter()
    with report.open(encoding="ascii") as stream:
        for reverse, duplicate, phase, name, x, status, result, value in csv.reader(stream, delimiter="\t"):
            key = int(reverse), int(duplicate), phase, name, int(x)
            if key not in pending:
                raise ValueError(f"wrong or duplicate dependency row {key}")
            pending.remove(key)
            success = expected[name, int(x)]
            target = name in MIGRATED
            reject = not baseline and target and phase != "both"
            want = (5, SENTINEL) if reject else (0, success)
            if (int(status), int(result)) != want or int(value) != success:
                raise ValueError(f"wrong dependency status or result {key}, got {status}/{result}, expected {want}")
            counts["neighbor" if not target else "rejected" if reject else "target"] += 1
    totals = {"neighbor": 3072, "target": 576} if baseline else {"neighbor": 3072, "target": 144, "rejected": 432}
    if pending or counts != totals:
        raise ValueError(f"missing dependency rows or wrong totals {counts}")
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--baseline", action="store_true")
    args = parser.parse_args()
    if args.baseline and not args.host:
        parser.error("--baseline needs --host")
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    out = args.out.resolve()
    out.mkdir(parents=True)
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        reference(dotnet, data)
    hashes, expected = oracle(data)
    print("Microsoft .NET", PATCH, "38 methods", len(expected), "rows", flush=True)
    if args.host:
        report = out / "actual.tsv"
        with report.open("xb") as stream:
            subprocess.run([args.host.resolve(), data / "HalfNeighbors.dll", runtime / "System.Runtime.dll",
                            runtime / "System.Private.CoreLib.dll", data / "oracle.tsv"],
                           stdout=stream, check=True, timeout=480)
        counts = validate(report, expected, args.baseline)
        print("PASS", "baseline" if args.baseline else "Half IL", "single and batch", counts)
        evidence = {"images": RUNTIME, "inputs": hashes, "host": sha(args.host),
                    "baseline": args.baseline, "report": sha(report), "counts": counts}
        (out / "result.json").write_text(json.dumps(evidence, indent=2), encoding="ascii")
    check_files(data, hashes)
    check_files(runtime, RUNTIME)


if __name__ == "__main__":
    main()
