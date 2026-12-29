"""Run actual object-bound generic numeric calls via the existing priority host."""
import argparse
from collections import Counter
import csv
import hashlib
from pathlib import Path
import shutil
import subprocess

from half_constrained_matrix import KINDS, PATCH, RUNTIME, check_files, generate


def fixture():
    lines = ["""using System;
using System.Numerics;

public static class HalfMatrix
{
    private static object Box<T>(T x) => x!;
    private static T Read<T>(object o) => (T)o;
    private static int Is<T>(object o) => o is T ? 1 : 0;
    private static D From<S, D>(object o, S fallback)
        where S : INumberBase<S> where D : INumberBase<D> =>
        D.CreateChecked(o is S value ? value : fallback);
    private static object Pack<S, D>(S x)
        where S : INumberBase<S> where D : INumberBase<D> =>
        D.CreateSaturating(x);
"""]
    tests = {}
    for name, tag in KINDS.items():
        value = f"unchecked(({tag})x)"
        if tag == "float":
            value = "BitConverter.Int32BitsToSingle(x)"
        if tag == "double":
            value = "x == 1 ? -0.0 : x == -1 ? double.NaN : (double)x"
        boxed = f"Box({value})"
        tests["From" + name] = (f"From<{tag}, Half>({boxed}, ({tag})7)", "System.Half::CreateChecked")
    tests["Fallback"] = ("From<uint, Half>(Box(x), 7u)", "System.Half::CreateChecked")
    tests["Packed"] = ("Read<Half>(Pack<int, Half>(x))", "System.Half::CreateSaturating")
    for name, (expr, method) in tests.items():
        tests[name] = (f"BitConverter.HalfToUInt16Bits({expr})", method)
    tests["Return"] = ("From<Half, int>(Box(BitConverter.UInt16BitsToHalf((ushort)(x & 0x3fff))), "
                       "BitConverter.UInt16BitsToHalf(0x4000))", "System.Int32::CreateChecked")
    half = "BitConverter.UInt16BitsToHalf((ushort)x)"
    tests["HalfBits"] = (f"BitConverter.HalfToUInt16Bits(Read<Half>(Box({half})))", None)
    tests["ConcreteLong"] = ("(int)(long)Box((long)x)", None)
    tests["ConcreteShort"] = ("Read<short>((short)x)", None)
    tests["NativeHigh"] = ("(int)((long)Read<nint>((nint)((long)x << 32)) >> 32)", None)
    tests["UnsignedHigh"] = ("(int)((ulong)(nuint)Box((nuint)((ulong)(uint)x << 32)) >> 32)", None)
    tests["ConcreteNative"] = ("Is<long>((nint)x) + 2 * Is<nint>((nint)x)", None)
    tests["ConcreteUnsigned"] = ("Box((nuint)x) is ulong ? 1 : 0", None)
    tests["ConcreteHalf"] = (f"BitConverter.HalfToUInt16Bits(Read<Half>({half}))", None)
    tests["NotUInt16"] = (f"Is<ushort>(Box({half}))", None)
    tests["NotHalf"] = ("Is<Half>(Box((ushort)x))", None)
    for left, right in [("int", "uint"), ("uint", "int"), ("long", "ulong"),
                        ("long", "nint"), ("nuint", "nint"), ("nint", "long"),
                        ("sbyte", "byte"), ("short", "ushort"), ("ushort", "char"),
                        ("double", "long"), ("float", "int")]:
        tests["Not" + left.title() + right.title()] = (f"Is<{right}>(Box(({left})x))", None)
    tests["Reuse"] = ("Is<int>(Box(x)) + 2 * Is<uint>(Box(x)) + 4 * Is<uint>(Box((uint)x))", None)
    for name, (expr, _) in tests.items():
        lines.append(f"    public static int {name}(int x) => {expr};")
    lines += [f"""    public static int BadCast(int x)
    {{
        try {{ return Read<ushort>(Box({half})); }}
        catch (InvalidCastException) {{ return -2; }}
    }}
    public static int NullCast(int x)
    {{
        try {{ return Read<int>(null); }}
        catch (NullReferenceException) {{ return -3; }}
    }}"""]
    tests["BadCast"] = tests["NullCast"] = (None, None)
    for name, expr in [("BadNative", "(int)Read<nint>(Box((long)x))"),
                       ("BadUnsigned", "(int)Read<uint>(Box(x))"),
                       ("BadNarrow", "Read<ushort>(Box((short)x))"),
                       ("BadHalf", "BitConverter.HalfToUInt16Bits(Read<Half>(Box((ushort)x)))")]:
        lines += [f"""    public static int {name}(int x)
    {{
        try {{ return {expr}; }}
        catch (InvalidCastException) {{ return -2; }}
    }}"""]
        tests[name] = (None, None)
    lines += ["    public static void Main()", "    {"]
    for name in tests:
        cells = "\\t".join(f"{{{name}({x})}}" for x in ("0", "1", "-1", "int.MinValue", "int.MaxValue"))
        lines.append(f'        Console.WriteLine($"HalfMatrix\\t{name}\\t{cells}");')
    lines += ["    }", "}"]
    return ("\n".join(lines) + "\n").encode("ascii"), tests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    code, cases = fixture()
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        generate(data, dotnet, code)
    if (data / "HalfMatrix.cs").read_bytes() != code:
        raise ValueError("stale fixture")
    caller = data / "HalfMatrix.dll"
    expected = data / "oracle.tsv"
    records = [line.split("\t") for line in expected.read_text().splitlines()]
    if [row[1] for row in records] != list(cases) or any(len(row) != 7 for row in records):
        raise ValueError("incomplete reference")
    proc = subprocess.run([args.host.resolve(), "--load", runtime / "System.Runtime.dll",
                           "--load", runtime / "System.Private.CoreLib.dll", caller, expected,
                           out / "dispatch.tsv", out / "managed.tsv"], capture_output=True, timeout=180)
    log = proc.stdout + proc.stderr
    (out / "host.log").write_bytes(log)
    print(log.decode("utf8", errors="replace")[-430:], flush=True)
    summary = f"methods={len(cases)} rows={5 * len(cases)} exceptions=0"
    if proc.returncode or summary.encode() not in log:
        raise ValueError("unexpected NovaCLR results")
    app = hashlib.sha256(caller.read_bytes()).hexdigest()
    core = RUNTIME["System.Private.CoreLib.dll"]
    requested = {k: method for k, (_, method) in cases.items() if method}
    roots = Counter()
    with (out / "managed.tsv").open(encoding="utf8") as stream:
        for row in csv.reader(stream, delimiter="\t"):
            if len(row) != 9 or row[-1] != "enter" or row[7] not in requested.values():
                continue
            name = row[0].split("::")[-1]
            if row[1] != app or row[5] != core or row[7] != requested[name] or not row[4].startswith("2B"):
                raise ValueError(f"unexpected conversion edge {row}")
            roots[name] += 1
    if roots != dict.fromkeys(requested, 5):
        raise ValueError(f"incomplete generic paths {roots}")
    print("PASS", summary, "managed conversion roots", sum(roots.values()))


if __name__ == "__main__":
    main()
