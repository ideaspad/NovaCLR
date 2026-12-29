"""Rebuild and run constrained generic math calls, Windows x64 .NET 10.0.14.

Use a matching release library and x64 Developer PowerShell in an empty folder.
cl /nologo /std:c++17 /MD /O2 /bigobj /W4 /WX /utf-8 /EHsc /I"$repo/src" /I"$repo/docs/contracts" `
    "$repo/tests/compat/bcl_audit/constrained_conversions.cpp" "$lib" /Fe:constrained.exe
python -B "$repo/tests/compat/bcl_audit/constrained_conversions.py" --host ./constrained.exe --out NEW
Use --reference-only instead of --host to prepare inputs for an independent
rerun with --replay NEW --host ./constrained.exe --out OTHER.
"""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files

FILES = dict(IMAGES, **{
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
})

# Each ordered type pair gets three distinct MethodSpecs. Other roots
# exercise permutations, the default body, both scopes and a two-hop relay.
VALUES = {
    "char": "(char)0, 'A', (char)127, (char)128, (char)255, (char)256, char.MaxValue",
    "sbyte": "sbyte.MinValue, -1, 0, 1, sbyte.MaxValue",
    "byte": "0, 1, 127, 128, 254, byte.MaxValue",
    "short": "short.MinValue, -129, -1, 0, 255, 256, short.MaxValue",
    "ushort": "0, 1, 255, 256, 32767, 32768, ushort.MaxValue",
    "int": "int.MinValue, -1, 0, 1, 255, 256, 65536, 16777217, int.MaxValue",
    "uint": "0, 1, 32767, 65535, 65536, 2147483648u, uint.MaxValue",
    # Halfway between adjacent floats, plus or minus one. Converting
    # through a double can erase the last bit before rounding to Single.
    "long": ("long.MinValue, int.MinValue - 1L, -1, 0, int.MaxValue, int.MaxValue + 1L, long.MaxValue, "
             "(1L << 62) + (1L << 38) + 1L, -((1L << 62) + (1L << 38) + 1L)"),
    "ulong": ("0, 127, 128, 255, 256, 4294967296, 9223372036854775808UL, ulong.MaxValue, "
              "(1UL << 63) + (1UL << 39) + 1UL, (1UL << 63) + (3UL << 39) - 1UL"),
    "float": "-0f, 0f, float.Epsilon, -123.75f, float.MaxValue, float.PositiveInfinity, float.NaN",
    "double": "-0d, 0d, double.Epsilon, -123.75, 2147483648d, double.NegativeInfinity, double.MaxValue, double.NaN",
    "nint": "nint.MinValue, -1, 0, 1, nint.MaxValue",
    "nuint": "0, 1, 65535, 65536, nuint.MaxValue",
}


def source():
    template = Path(__file__).with_name("ConstrainedConversions.cs.in").read_text(encoding="utf-8")
    roots, calls = [], []
    total = 0
    for src, values in VALUES.items():
        calls.append(f"var a_{src} = new {src}[] {{ {values} }};")
        for dst in VALUES:
            cases = [
                ("Checked", f"Checked<{src}, {dst}>"),
                ("Saturating", f"Reversed<{dst}, {src}>"),
                ("Truncating", f"Truncating<{src}, {dst}>"),
            ]
            if dst == "char" or src == "int" or src == dst:
                cases += [
                    ("Saturating", f"Mixed<{dst}>.Owner<{src}>"),
                    ("Truncating", f"Mixed<{src}>.Method<{dst}>"),
                    ("Saturating", f"Mixed<{src}>.Relay<{dst}>"),
                ]
            if src == "int":
                cases.append(("Checked", f"Mixed<{dst}>.Literal"))
                cases.append(("Checked", f"Ignore<{src}, {dst}, uint>"))
            for index, (mode, callee) in enumerate(cases):
                name = f"Route_{src}_{dst}_{index}"
                roots.append(f"public static {dst} {name}({src} value) => {callee}(value);")
                calls.append(f'Run<{src}, {dst}>(a_{src}, {name}, "Create{mode}");')
                total += len(values.split(","))
    text = template.replace("/*ROOTS*/", "\n    ".join(roots)).replace("/*RUN*/", "\n        ".join(calls))
    return text, len(roots), total


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def prepare(dotnet, out, code):
    root = dotnet.parent
    compiler = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    (out / "Oracle.cs").write_text(code, encoding="utf-8")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "Oracle.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:Oracle.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "Oracle.cs"],
                   cwd=out, check=True, timeout=240)
    with (out / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "Oracle.dll"], stdout=stream, cwd=out, check=True, timeout=240)
    baseline = {name: sha(out / name) for name in ("Oracle.cs", "Oracle.dll", "oracle.tsv")}
    (out / "inputs.json").write_text(json.dumps(baseline, indent=2), encoding="utf-8")


def validate(report, rows, expected):
    lines = report.read_text(encoding="utf-8").splitlines()
    if not lines or not lines[-1].startswith(f"PASS {expected} linq_sites=8 "):
        raise ValueError(f"incomplete runtime evidence: {report}")
    actual = Counter()
    potential = set()
    for reference, line in zip(rows, lines[:len(rows)], strict=True):
        native = line.split()
        if (len(reference) != 21 or len(native) != 15 or native[:6] != reference[1:7] or
                native[7:12] != reference[9:11] + reference[7:9] + reference[11:12]):
            raise ValueError(f"wrong native site: {line}")
        counts = list(map(int, native[12:]))
        if not int(reference[11]) >= counts[0] >= counts[1] >= counts[2] >= 0:
            raise ValueError(f"wrong helper counts: {line}")
        for offset, count in zip((13, 16, 19), counts):
            key = tuple(map(int, reference[offset:offset + 2]))
            if key[0]:
                potential.add(key)
            if count:
                actual[key] += count
    observed = {}
    for line in lines[len(rows):-1]:
        tag, token, arg, count = line.split()
        key = int(token), int(arg)
        if tag != "helper" or key in observed or int(count) <= 0:
            raise ValueError(f"invalid helper row: {line}")
        observed[key] = int(count)
    summary = dict(item.split("=") for item in lines[-1].split()[1:])
    if (observed != dict(actual) or not set(actual) < potential or
            int(summary["helper_closures"]) != len(actual) or
            int(summary["helper_bodies"]) != len({t for t, _ in actual}) or
            sum(int(summary[k]) for k in ("from", "to", "forwarded")) != actual.total()):
        raise ValueError(f"unexpected executed helper inventory: {report}")
    return lines[-1], len(potential)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path, nargs="+")
    mode.add_argument("--reference-only", action="store_true")
    args = parser.parse_args()
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, FILES)
    code, sites, cases = source()
    out = args.out.resolve()
    out.mkdir(parents=True)
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        prepare(dotnet, out, code)
    files = json.loads((data / "inputs.json").read_text(encoding="utf-8"))
    if set(files) != {"Oracle.cs", "Oracle.dll", "oracle.tsv"} or (data / "Oracle.cs").read_text("utf-8") != code:
        raise ValueError("reference source or manifest drift")
    check_files(data, files)
    lines = (data / "oracle.tsv").read_text(encoding="utf-8").splitlines()
    rows = [row.split() for row in lines if row.startswith("site ")]
    sums = [row.split() for row in lines if row.startswith("linq ")]
    if (len(rows) != sites or len(lines) != sites + cases + 4 or len({r[2] for r in rows}) != sites
            or len(sums) != 4 or len({r[1] for r in sums}) != 4):
        raise ValueError("incomplete reference")
    expected = f"sites={sites} inputs={cases} closures={3 * len(VALUES)**2}"
    print("Microsoft .NET", expected)
    for index, host in enumerate(args.host or []):
        report = out / f"native-{index}.tsv"
        with report.open("xb") as stream:
            subprocess.run([host.resolve(), data / "Oracle.dll", runtime / "System.Runtime.dll",
                            runtime / "System.Private.CoreLib.dll", runtime / "System.Linq.dll", data / "oracle.tsv"],
                           stdout=stream, cwd=out, check=True, timeout=1200)
        result, possible = validate(report, rows, expected)
        print(host.name, result, f"possible_helpers={possible}")
        (out / f"native-{index}.json").write_text(json.dumps(
            {"assemblies": FILES, "oracle": files, "host": sha(host), "report": sha(report)}, indent=2),
            encoding="utf-8")
    check_files(runtime, FILES)
    check_files(data, files)


if __name__ == "__main__":
    main()
