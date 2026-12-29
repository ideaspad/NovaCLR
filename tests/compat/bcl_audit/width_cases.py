"""Compare scalar overloads through two independent DLLs with the .NET 10.0.14 oracle."""
import argparse
from pathlib import Path
import subprocess

from external_cases import build
from migration import require, run
from scalar_cases import args, framework, reference


# Each overloaded Map has a distinct CLI signature. The entry point remains
# i32(i32). Observe each half of a 64-bit result independently, without hashing.
OVERLOADS = [
    ("bool", "x < 0", "!v"),
    ("char", "(char)(x ^ 0x8000)", "(char)(v ^ 0x7fff)"),
    ("sbyte", "(sbyte)(x ^ 0x80)", "(sbyte)(v + 1)"),
    ("byte", "(byte)(x ^ 0x80)", "(byte)(v - 1)"),
    ("short", "(short)(x ^ 0x8000)", "(short)(v + 1)"),
    ("ushort", "(ushort)(x ^ 0x8000)", "(ushort)(v - 1)"),
    ("uint", "(uint)x", "v >> 1"),
    ("long", "((long)x << 32) | (uint)~x", "v >> 1"),
    ("ulong", "((ulong)(uint)x << 32) | (uint)~x", "v >> 1"),
    ("nint", "((nint)x << 32) | (nint)(uint)~x", "v >> 1"),
    ("nuint", "((nuint)(uint)x << 32) | (uint)~x", "v >> 1"),
    ("float", "BitConverter.Int32BitsToSingle(x)", "v"),
    ("double", "BitConverter.Int64BitsToDouble(((long)x << 32) | (uint)(x & 1))", "v"),
]
MIXED = "bool b, ushort u, long l, nint n, float f, double d"


def entries():
    for kind, value, _ in OVERLOADS:
        expr = f"Second.Calc.Map({value})"
        if kind == "bool":
            expr += " ? 1 : 0"
        elif kind == "float":
            expr = f"BitConverter.SingleToInt32Bits({expr})"
        elif kind == "double":
            expr = f"BitConverter.DoubleToInt64Bits({expr})"
        name = kind.capitalize()
        if kind in ("long", "ulong", "nint", "nuint", "double"):
            yield name + "High", f"({expr}) >> 32"
            name += "Low"
        yield name, expr
    yield "SinglePrecision", "BitConverter.SingleToInt32Bits(Second.Calc.Map(16777216f + x))"
    yield "DoublePrecision", "BitConverter.DoubleToInt64Bits(Second.Calc.Map(9007199254740992d + x))"
    yield "Mixed", "Second.Calc.Mix(x < 0, (ushort)x, (long)x << 41, (nint)~x, x + 0.25f, x - 0.5d)"


def prepare(out):
    out.mkdir(parents=True)
    tail_methods = [f"    public static {t} Map({t} v) => unchecked({body});" for t, _, body in OVERLOADS]
    tail_methods.append(f"""    public static int Mix({MIXED}) =>
        unchecked((int)((b ? (l >> 37) : (long)n) ^ u ^ (f > 0 ? 267 : -593) ^ (d < 0 ? 77 : -29)));""")
    tail = build(out / "tail", "Tail",
                 "namespace Third; public static class Calc {\n" + "\n".join(tail_methods) + "\n}",
                 "</PropertyGroup>")
    # Reverse the declaration order so a MethodDef row in Middle is never
    # sufficient to identify the target in Tail.
    middle_methods = [f"    public static int Mix({MIXED}) => Third.Calc.Mix(b, u, l, n, f, d);"]
    middle_methods.extend(f"    public static {t} Map({t} v) => Third.Calc.Map(v);"
                          for t, _, _ in reversed(OVERLOADS))
    middle = build(out / "middle", "Middle",
                   "namespace Second; public static class Calc {\n" + "\n".join(middle_methods) + "\n}",
                   "</PropertyGroup>" + reference("Tail", "tail"))
    methods = dict(entries())
    wrappers = "\n".join(f"    public static int {name}(int x) => unchecked((int)({expr}));"
                         for name, expr in methods.items())
    writer = "\n".join(f"        Write(nameof({name}), {name});" for name in methods)
    caller = build(out / "caller", "Client", """using System;
public static class Entry {
""" + wrappers + """
    private static void Write(string name, Converter<int, int> method) {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(args, method)));
    }
    public static void Main() {
        if (IntPtr.Size != 8) throw new PlatformNotSupportedException();
""" + writer + """
    }
}""", "<OutputType>Exe</OutputType></PropertyGroup>" + reference("Middle", "middle"))
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=60)
    lines = oracle.splitlines(keepends=True)
    require([row.split(b"\t")[1].decode("ascii") for row in lines] == list(methods), "oracle workload")
    (out / "cases.tsv").write_bytes(oracle)
    (out / "char.tsv").write_bytes(lines[list(methods).index("Char")])
    return caller, middle, tail, len(methods)


def verify(hosts, runtime, out, baseline):
    fx = framework(runtime)
    caller, middle, tail, count = prepare(out)
    plain = hosts / "priority_plain.exe"
    audit = hosts / "bcl_audit_host.exe"
    images = [middle, tail, *fx]
    rows = 5 * count
    for host in (plain, audit):
        trace = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        log = out / (host.stem + ".log")
        try:
            result = run(host, *args(images), caller, out / "cases.tsv", *trace, status=int(baseline))
        except ValueError as error:
            log.write_bytes(str(error).encode("utf-8"))
            raise
        log.write_bytes(result.encode("utf-8"))
        require(f"methods={count} rows={rows} exceptions=0" in result, result)
        if baseline:
            require(result.count("status=5") == rows, result)
    if baseline:
        print(f"PASS reproduced {rows} rejected wide scalar calls per phase-two host")
        return
    require((out / "priority_plain.log").read_bytes() == (out / "bcl_audit_host.log").read_bytes(),
            "plain and audit outputs differ")
    print(f"PASS {rows} scalar results per host including overloads, mixed arguments and floating-point bits")
    # The evaluation stack represents both Char and UInt16 as I4. Their raw
    # signature bytes must still match independently for arguments and returns.
    for label, signature in (("parameter", "char Map(ushort v) => (char)v;"),
                             ("result", "ushort Map(char v) => v;")):
        bad = build(out / label, "Tail", "namespace Third; public static class Calc { public static "
                    + signature + " }", "</PropertyGroup>")
        rejected = run(plain, *args([middle, bad, *fx]), caller, out / "char.tsv", status=1)
        (out / (label + ".log")).write_bytes(rejected.encode("utf-8"))
        require(rejected.count("status=5") == 5, rejected)
    print("PASS equal-width parameter and return mismatches rejected independently")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.baseline)
