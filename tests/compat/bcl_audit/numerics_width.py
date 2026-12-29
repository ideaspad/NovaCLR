"""Public Vector<int> regression for the portable and AVX2 builds.

Run numerics_width.py --hosts DIR --runtime FX --out NEW --gate portable|default.
The gate selects the required NovaCLR behavior. Both .NET 10.0.14 oracles are
always measured on the same AVX2 machine. No hardware override is applied to
the native hosts. Lane semantics alone do not prove SIMD instruction emission.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import subprocess

from external_cases import build
from migration import EVIDENCE, require
from scalar_cases import args, framework


INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = ("Count", "Fixed128", "Fixed256", "Add", "Replace", "Read", "ArrayLoad", "ArrayStore", "Load", "Store")
SOURCE = r"""
using System;
using System.Numerics;
using System.Runtime.Intrinsics;
using System.Runtime.Intrinsics.X86;

public static class NumericsWidth
{
    public static int Count(int x) => Vector<int>.Count;
    public static int Fixed128(int x) => Vector128<int>.Count;
    public static int Fixed256(int x) => Vector256<int>.Count;
    public static int Add(int x)
    {
        var left = Vector.CreateSequence(x, 7);
        var right = new Vector<int>(13);
        return Vector.GetElement(left + right, Vector<int>.Count - 1);
    }
    public static int Replace(int x)
    {
        int last = Vector<int>.Count - 1;
        var v = new Vector<int>(x);
        var changed = Vector.WithElement(v, last, x + 31 + last);
        return changed[last] + changed[last - 1] + v[last];
    }
    public static int Read(int x)
    {
        var v = Vector.CreateSequence(x, 37);
        return v[Vector<int>.Count - 1];
    }
    public static int ArrayLoad(int x)
    {
        int[] src = new int[10];
        for (int i = 0; i < 10; ++i) src[i] = x + 23 * i;
        var v = new Vector<int>(src, 1);
        return Vector.GetElement(v, Vector<int>.Count - 1);
    }
    public static int ArrayStore(int x)
    {
        int[] dst = new int[10];
        for (int i = 0; i < 10; ++i) dst[i] = -13;
        var v = Vector.CreateSequence(x, 3);
        v.CopyTo(dst, 1);
        if (dst[0] != -13 || dst[Vector<int>.Count + 1] != -13) return 0;
        int hash = 0;
        for (int i = 0; i < 10; ++i) hash = hash * 31 + dst[i];
        return hash;
    }
    public static int Load(int x)
    {
        int[] src = new int[10];
        for (int i = 0; i < 10; ++i) src[i] = x + 5 * i;
        var v = Vector.LoadUnsafe(ref src[1]);
        return v[Vector<int>.Count - 1];
    }
    public static int Store(int x)
    {
        int[] dst = new int[10];
        for (int i = 0; i < 10; ++i) dst[i] = -17;
        var v = Vector.CreateSequence(x, 19);
        Vector.StoreUnsafe(v, ref dst[1]);
        if (dst[0] != -17 || dst[Vector<int>.Count + 1] != -17) return 0;
        int hash = 0;
        for (int i = 0; i < 10; ++i) hash = hash * 31 + dst[i];
        return hash;
    }

    private static void Row(string name, Func<int,int> method)
    {
        Console.WriteLine($"NumericsWidth\t{name}\t{method(0)}\t{method(1)}\t{method(-1)}\t{method(int.MinValue)}\t{method(int.MaxValue)}");
    }
    public static void Main()
    {
        Console.Error.WriteLine($"{Environment.Version} {Vector.IsHardwareAccelerated} {Avx2.IsSupported} {Vector<int>.Count}");
        Console.Error.WriteLine(typeof(Vector<int>).Assembly.Location);
""" + "".join(f"        Row(nameof({k}), {k});\n" for k in METHODS) + "    }\n}\n"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(out, label, command, env=None):
    result = subprocess.run(command, env=env, cwd=out, capture_output=True, timeout=180)
    (out / (label + ".out")).write_bytes(result.stdout)
    (out / (label + ".err")).write_bytes(result.stderr)
    return result.returncode, result.stdout.decode("utf-8").splitlines(), result.stderr.decode("utf-8").splitlines()


def oracle(out, runtime, dll, label):
    env = os.environ.copy()
    if label == "portable":
        env["DOTNET_EnableHWIntrinsic"] = "0"
    code, lines, info = run(out, label, ["dotnet", "exec", "--fx-version", "10.0.14", dll], env)
    expected = "10.0.14 True True 8" if label == "default" else "10.0.14 False False 4"
    require(code == 0 and len(info) == 2 and info[0] == expected, (label, info))
    require(Path(info[1]).samefile(runtime / "System.Private.CoreLib.dll"), "wrong reference CoreLib")
    rows = [line.split("\t") for line in lines]
    require([r[:2] for r in rows] == [["NumericsWidth", name] for name in METHODS], "oracle methods")
    require(all(len(r) == 2 + len(INPUTS) for r in rows), "oracle inputs")
    values = {r[1]: tuple(map(int, r[2:])) for r in rows}
    for key, lanes in (("Count", int(expected[-1])), ("Fixed128", 4), ("Fixed256", 8)):
        require(values[key] == (lanes,) * len(INPUTS), (label, key, values[key]))
    (out / (label + ".tsv")).write_text("\n".join(lines) + "\n", encoding="ascii")
    return values


def expected_host(reference, actual):
    # Check every mismatch as well as every PASS line, including the run
    # with the other oracle. A nonspecific host failure cannot satisfy this.
    passes, errors = [], []
    for method in METHODS:
        if reference[method] == actual[method]:
            passes.append(f"PASS NumericsWidth::{method} {len(INPUTS)}")
        else:
            for x, want, got in zip(INPUTS, reference[method], actual[method], strict=True):
                if want != got:
                    errors.append(f"NumericsWidth::{method} input={x} expected={want} actual={got} status=0")
    count = len(METHODS)
    passes.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    return int(bool(errors)), passes, errors


def verify(out, runtime, hosts, gate):
    out.mkdir(parents=True)
    require(not any(k.upper() in ("DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC")
                    for k in os.environ), "unset hardware overrides for the default reference")
    images = [*framework(runtime), runtime / "System.Numerics.Vectors.dll", runtime / "System.Runtime.Intrinsics.dll"]
    with (EVIDENCE / "loads.csv").open(encoding="utf-8") as stream:
        locked = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    for image in images:
        require(digest(image) == locked[image.name], image.name)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": "10.0.403", "rollForward": "disable"}}))
    dll = build(out / "caller", "WidthProbe", SOURCE,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                "<Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget></PropertyGroup>")
    plain, audit = (hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    inputs = [plain, audit, dll, *images]
    hashes = {p.name: digest(p) for p in inputs}
    refs = {label: oracle(out, runtime, dll, label) for label in ("default", "portable")}
    for method in METHODS:
        if method not in ("Fixed128", "Fixed256"):
            require(refs["default"][method] != refs["portable"][method], "not width-sensitive: " + method)

    def check(label, preloads, oracle_name):
        command = [*args(preloads), dll, out / (oracle_name + ".tsv")]
        dispatch = out / (label + ".dispatch.tsv")
        managed = out / (label + ".managed.tsv")
        observed = run(out, label + ".plain", [plain, *command])
        traced = run(out, label + ".audit", [audit, *command, dispatch, managed])
        require(traced == observed, label + ": plain/audit disagreement")
        require(observed == expected_host(refs[oracle_name], refs[gate]),
                f"{label}: unexpected status or output for {gate} gate, see {label}.plain.err")
        callers = {line.split("\t")[0] for line in dispatch.read_text(encoding="utf-8").splitlines()}
        require({"NumericsWidth::" + name for name in METHODS} <= callers, label + ": missing dispatch")

    check(gate, images, gate)
    other = "portable" if gate == "default" else "default"
    check(other, images, other)
    # These operations were usable on the portable host without any preloads.
    # Omitting a facade or its target must not select a different lane width.
    check("bare", [], gate)
    for image in images:
        check("without-" + image.stem, [p for p in images if p != image], gate)
    require(hashes == {p.name: digest(p) for p in inputs}, "input drift")
    summary = {"gate": gate, "rows": len(INPUTS) * len(METHODS), "lanes": refs[gate]["Count"][0],
               "cross_mismatches": len(expected_host(refs[other], refs[gate])[2]),
               "omission_cases": len(images) + 1, "sha256": hashes}
    (out / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"PASS {gate}: {summary['rows']} values, {summary['lanes']} lanes, "
          f"{summary['cross_mismatches']} verified differences vs {other}, "
          f"{summary['omission_cases']} omission cases, plain and audit")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--gate", choices=("portable", "default"), default="default")
    options = parser.parse_args()
    verify(options.out.resolve(), options.runtime.resolve(), options.hosts.resolve(), options.gate)
