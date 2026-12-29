"""Check pre-existing constrained integer adapters across the bit migration.

Run with Python 3.11+, SDK 10.0.403 and the .NET 10.0.14 Windows x64 images.
Use --runtime FX --baseline OLD --prefer LINKED --removed FINAL --out FRESH.
Both host variants must agree with the .NET reference and with each other.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


OPERATIONS = ("PopCount", "RotateLeft", "RotateRight", "Min", "Max", "Sign")
CODE = """using System;
using System.Numerics;

public static class Entry
{
    static T Count<T>(T x) where T : IBinaryInteger<T> => T.PopCount(x);
    static T Left<T>(T x, int n) where T : IBinaryInteger<T> => T.RotateLeft(x, n);
    static T Right<T>(T x, int n) where T : IBinaryInteger<T> => T.RotateRight(x, n);
    static T Low<T>(T x, T y) where T : INumber<T> => T.Min(x, y);
    static T High<T>(T x, T y) where T : INumber<T> => T.Max(x, y);
    static int Direction<T>(T x) where T : INumber<T> => T.Sign(x);

    public static int PopCount(int x) => Count(x);
    public static int RotateLeft(int x) => Left(unchecked(x ^ (int)0x89ABCDEF), x);
    public static int RotateRight(int x) => Right(unchecked(x ^ (int)0x89ABCDEF), x);
    public static int Min(int x) => Low(x, ~x);
    public static int Max(int x) => High(x, ~x);
    public static int Sign(int x) => Direction(x);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        static void Row(string name, int[] inputs, Converter<int, int> method)
        {
            Console.WriteLine("Entry\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, method)));
        }
""" + "".join(f"        Row(nameof({name}), inputs, {name});\n" for name in OPERATIONS) + "    }\n}\n"


def expected_dispatch():
    # The first call identifies the generic instantiation. The constrained call
    # then reports the interface MemberRef and the GenericNumber adapter ID.
    targets = (("Count", 1, 1, 0x24), ("Left", 8, 2, 0x25), ("Right", 8, 2, 0x26),
               ("Low", 3, 2, 0x4A), ("High", 3, 2, 0x47), ("Direction", 1, 1, 0x4D))
    result = []
    for rid, (entry_name, target) in enumerate(zip(OPERATIONS, targets, strict=True), 1):
        name, outer, inner, operation = target
        entry, method = "Entry::" + entry_name, "Entry::" + name
        calls = [[entry, f"IL_{outer:04X}", "28", f"2B{rid:06X}", entry, f"06{rid + 6:06X}"],
                 [method, f"IL_{inner + 6:04X}", "28", f"0A{rid + 12:06X}", entry, f"06{rid:06X}"],
                 [method, f"IL_{inner:04X}", "10119", f"{operation:08X}", entry, f"06{rid:06X}"]]
        result.extend(calls * len(INPUTS))
    return result


def run(options):
    out = options.out.resolve()
    out.mkdir(parents=True)
    fx = framework(options.runtime.resolve())
    caller = build(out / "caller", "IntegerAdapters", CODE, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          timeout=120, capture_output=True, check=True)
    require(digest(Path(proc.stderr.decode("utf-8").strip())) == CORE, "wrong reference implementation")
    (out / "oracle.tsv").write_bytes(proc.stdout)
    cases = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in cases if len(r) == 7 and r[0] == "Entry"] == list(OPERATIONS)
            and len(cases) == len(OPERATIONS), "adapter inventory")
    rows = {name: list(map(int, values)) for _, name, *values in cases}
    builds = {key: getattr(options, key).resolve() for key in ("baseline", "prefer", "removed")}
    files = [Path(__file__), *fx, caller, out / "oracle.tsv"]
    files.extend(path / host for path in builds.values() for host in ("priority_plain.exe", "bcl_audit_host.exe"))
    pins = {p: digest(p) for p in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in pins.items()), encoding="utf-8")
    expected = expected_dispatch()
    for label, images in (("full", fx), ("bare", [])):
        for phase, hosts in builds.items():
            name = phase + "-" + label
            observed, dispatch, managed = invoke(hosts, out, name, images, caller, rows)
            for key, values in rows.items():
                require([observed[key, x] for x in INPUTS] == answers(key, values, "legacy"),
                        name + " constrained value " + key)
            require(dispatch == expected and managed.stat().st_size == 0, name + " unexpected adapter route")
            print("PASS", name, len(observed), "values", len(dispatch), "dispatches", flush=True)
    require(all(digest(p) == h for p, h in pins.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "baseline", "prefer", "removed", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    run(parser.parse_args())
