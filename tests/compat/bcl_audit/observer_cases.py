"""TASK-054 independent byte-array observation on .NET 10.0.14 Windows x64.

python -B tests/compat/bcl_audit/observer_cases.py --hosts HOSTS --runtime FX --out NEW
Checks all call sites and dispatch pairs with and without framework dependencies.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import framework


# Include both signs of zero, infinity, quiet and signaling NaNs, subnormals,
# normal boundaries and the largest finite values. Compare every payload bit.
PATTERNS = {
    32: (0, 0x80000000, 0x7F800000, 0xFF800000, 1,
         0x7FC12345, 0xFFC56789, 0x7F800001, 0xFF812345, 0x80000001,
         0x007FFFFF, 0x00800000, 0xFF7FFFFF, 0xBF800001, 0x7FBFFFFF,
         0x7F7FFFFF, 0x807FFFFF, 0x80800000, 0x3FC00000, 0xBFC00000,
         0x7FFFFFFF, 0xFFFFFFFF, 0xFFA12345, 0x7FC00001, 0xFFC00001),
    64: (0, 0x8000000000000000, 0x7FF0000000000000, 0xFFF0000000000000, 1,
         0x7FF80000DEADBEEF, 0xFFFC012389ABCDEF, 0x7FF0000000000001, 0xFFF4000076543210, 0x8000000000000001,
         0x000FFFFFFFFFFFFF, 0x0010000000000000, 0xFFEFFFFFFFFFFFFF, 0xBFF0000000000001, 0x7FF0000100000000,
         0x7FEFFFFFFFFFFFFF, 0x800FFFFFFFFFFFFF, 0x8010000000000000, 0x3FF8000000000000, 0xBFF8000000000000,
         0x7FFFFFFFFFFFFFFF, 0xFFFFFFFFFFFFFFFF, 0xFFF0123456789ABC, 0x7FF8000000000001, 0xFFF8000000000001),
}

# These array overloads are the complete permitted trace. No scalar bit conversion
# or Single/Double.IsNegative can establish its own expected answer.
# CLI primitive tag -> name, GetBytes MethodDef, ToX(byte[],int) MethodDef, operation index.
TYPES = {
    8: ("Int32", "06000D18", "06000D30", 4),
    9: ("UInt32", "06000D20", "06000D38", 5),
    10: ("Int64", "06000D1A", "06000D32", 6),
    11: ("UInt64", "06000D22", "06000D3A", 7),
    12: ("Single", "06000D28", "06000D40", 8),
    13: ("Double", "06000D2A", "06000D42", 9),
}


def site(tag, read):
    name, store, load, index = TYPES[tag]
    if read:
        return load, "System.BitConverter::To" + name, f"0002{tag:02X}1D0508", 26 + index
    return store, "System.BitConverter::GetBytes", f"00011D05{tag:02X}", index


def entries():
    for width, patterns in PATTERNS.items():
        require(len(set(patterns)) == len(patterns) == 25, "input pattern drift")
        size = width // 8
        real = 12 if width == 32 else 13
        errors = {
            "Null": ("(byte[])null", 0, 1), "Empty": ("new byte[0]", 0, 2),
            "Negative": (f"new byte[{size}]", -1, 2), "End": (f"new byte[{size}]", size, 2),
            "Short": (f"new byte[{size}]", 1, 3),
        }
        for integer in ((8, 9) if width == 32 else (10, 11)):
            kind = TYPES[integer][0]
            read = "BitConverter.To" + kind
            ops = [site(integer, False), site(real, True), site(real, False), site(integer, True)]
            for label in ("Bits", *errors):
                # Each failure is followed by a payload-sensitive read in the same method.
                prefix = ""
                calls = ops
                if label != "Bits":
                    data, offset, expected = errors[label]
                    prefix = f"""int reason = 0;
        try {{ {read}({data}, {offset}); }}
        catch (ArgumentNullException) {{ reason = 1; }}
        catch (ArgumentOutOfRangeException) {{ reason = 2; }}
        catch (ArgumentException) {{ reason = 3; }}
        if (reason != {expected}) return 0x13572468;
        """
                    calls = [site(integer, True), *ops]
                for start in range(0, 25, 5) if label == "Bits" else (5,):
                    values = patterns[start:start+5]
                    raw = choose([f"unchecked(({kind})0x{p:X}UL)" for p in values])
                    number = f"BitConverter.To{TYPES[real][0]}(BitConverter.GetBytes({raw}), 0)"
                    result = f"{read}(BitConverter.GetBytes({number}), 0)"
                    for word in range(width // 32):
                        key = f"{kind}_{label}_{start}_{word}"
                        expr = result if not word else f"((ulong){result} >> 32)"
                        code = f"    public static int {key}(int x) {{ {prefix}return unchecked((int){expr}); }}"
                        wants = [((p >> (32*word)) + 2**31) % 2**32 - 2**31 for p in values]
                        require(0x13572468 not in wants, "error marker collision")
                        yield key, code, calls, wants


# Inspect the fixed generated wrappers only. The audit must match every decoded site.
ORACLE = r"""
    private static void Write(string name, Converter<int, int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
        var m = method.Method;
        var il = m.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var t = m.Module.ResolveMethod(raw);
            if (!t.IsStatic || t.DeclaringType != typeof(BitConverter)) throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t{t.MetadataToken:X8}\t" +
                $"{t.DeclaringType.FullName}::{t.Name}\t" + Convert.ToHexString(m.Module.ResolveSignature(raw)));
            i += 4;
        }
    }
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""


def prepare(out):
    code, writer, calls, expected = [], [], {}, {}
    for name, body, ops, values in entries():
        code.append(body)
        writer.append(f"        Write(nameof({name}), {name});")
        calls[name], expected[name] = ops, values
    source = "\n".join(["using System;", "public static class Entry {", *code, ORACLE, *writer, "    }", "}"])
    caller = build(out / "caller", "Observer", source, "<OutputType>Exe</OutputType>" + PROJECT)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_bytes(ref.stderr)
    core, *metadata = ref.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference CoreLib")
    rows = [r.split("\t") for r in ref.stdout.decode("ascii").splitlines()]
    require(len(rows) == len(calls) == 60 and [r[1] for r in rows] == list(calls), "wrong oracle inventory")
    for owner, name, *words in rows:
        require(owner == "Entry" and list(map(int, words)) == expected[name], "oracle mismatch " + name)
    sites = defaultdict(list)
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    require(set(sites) == set(calls), "wrong site inventory")
    dispatch = []
    for name, ops in calls.items():
        require(len(sites[name]) == len(ops), "unexpected call count " + name)
        entry = "Entry::" + name
        pair = []
        for row, (token, target, signature, operation) in zip(sites[name], ops):
            method, offset, raw = row[:3]
            require(row[3:] == [token, target, signature], "wrong observer overload " + name)
            pair.extend([[entry, offset, "28", raw, entry, method],
                         [entry, offset, "100A3", f"{operation:08X}", entry, method]])
        dispatch.extend(pair * len(INPUTS))
    return caller, expected, dispatch


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, expected, dispatch = prepare(out)
    paths = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    table = ["case\twidth\tinput\tsigned_read\tunsigned_read"]
    for label, deps in (("absent", []), ("loaded", fx)):
        actual, trace, managed = invoke(hosts, out, label, deps, caller, expected)
        for name, words in expected.items():
            require([actual[name, x] for x in INPUTS] == [(v, 0) for v in words], label + " wrong word " + name)
        require(trace == dispatch and not managed.read_bytes(), label + " unapproved call, service or IL entry")
        for width, patterns in PATTERNS.items():
            for i, value in enumerate(patterns):
                row = [label, str(width), f"{value:0{width//4}X}"]
                for kind in ("Int", "UInt"):
                    bits = 0
                    for word in range(width // 32):
                        name = f"{kind}{width}_Bits_{i//5*5}_{word}"
                        bits |= (actual[name, INPUTS[i%5]][0] & 0xffffffff) << (32 * word)
                    require(bits == value, "incomplete bit reconstruction")
                    row.append(f"{bits:0{width//4}X}")
                table.append("\t".join(row))
        print(f"PASS {label} 50 patterns x signed/unsigned arrays, 150 raw + 150 recovery words, "
              f"{len(trace)//2} checked calls, zero scalar bit conversions or IsNegative")
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed during capture")
    (out / "bits.tsv").write_text("\n".join(table) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve())
