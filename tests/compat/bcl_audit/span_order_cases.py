"""Differential test of linked MemoryExtensions bodies, SDK 10.0.403 / CoreLib 10.0.14.

python -B tests/compat/bcl_audit/span_order_cases.py --hosts NEW --runtime FX --out DIR [--before OLD] [--replay DIR]
DIR is new. The Oracle runs separately. Both hosts receive the caller and
runtime implementation images only, without any reference trace. Replay
reuses the two compiled fixtures and reruns the CLR and all host checks.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework

MEMORY = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
NUMBERS = ("Boolean", "SByte", "Int16", "UInt16", "Int32", "UInt32", "Int64", "UInt64", "Single", "Double")
FLOATS = ("Single", "Double")
METHODS = {
    "SequenceCompareTo": ("060019C9", "060019A5"),
    "SequenceEqual": ("060019C6", "060019A4"),
    "StartsWith": ("060019CC", "060019CB"),
    "EndsWith": ("060019CF", "060019CE"),
    "IndexOf": ("060019A6", "06001979"),
    "LastIndexOf": ("060019AA", "0600197B"),
    "Count": ("06001A0F", "06001A0E"),
    "Contains": ("06001958", "06001957"),
    "IndexOfPair": ("060019A8", "0600197A"),
    "LastIndexOfPair": ("060019AC", "0600197C"),
    "StartsWithOne": ("060019D1", None),
    "EndsWithOne": ("060019D3", None),
}


def items():
    for elem in NUMBERS:
        for writable in (False, True):
            view = "Span" if writable else "ReadOnlySpan"
            prefix = elem + ("Write" if writable else "Read")
            value = {
                "Boolean": "(x & 1) != 0", "SByte": "(sbyte)(x ^ 0x84)",
                "Int16": "(short)(x ^ 0xbe12)", "UInt16": "(ushort)(x ^ 0xbe12)",
                "Int32": "x", "UInt32": "(uint)x ^ 0xef000013u",
                "Int64": "((long)x << 32) ^ 0x1abcdefL", "UInt64": "(ulong)(uint)x << 32",
                "Single": "x == 0 ? float.NaN : x == 1 ? -0.0f : x == -1 ? float.PositiveInfinity : (float)x",
                "Double": "x == 0 ? double.NaN : x == 1 ? -0.0 : x == -1 ? double.NegativeInfinity : (double)x",
            }[elem]
            data = f"""
        T v = {value};
        T[] a = new T[23], b = new T[21];
        a[9] = v; a[18] = v;
        b[8] = (x & 2) == 0 ? v : default;
        b[17] = v;
        {view}<T> left = a;
        ReadOnlySpan<T> right = b;
        var first = left.Slice(2, 18);
        var next = right.Slice(1, (x & 1) == 0 ? 18 : 17);
        GC.Collect();"""
            for call, pair in METHODS.items():
                method = call.removesuffix("Pair").removesuffix("One")
                if not pair[int(writable)]:
                    continue
                if call.endswith("Pair") and elem in ("Boolean", "SByte", "Int16", "UInt16"):
                    continue
                if call.endswith("One"):
                    other = "v"
                    first = "first.Slice(7, x == 1 ? 0 : 10)"
                elif call in ("IndexOf", "LastIndexOf", "Contains", "Count"):
                    first = "first.Slice(0, x == 1 ? 0 : (x < 0 ? 13 : 18))"
                    other = "x == int.MaxValue ? !v : v" if elem == "Boolean" else "x == int.MaxValue ? (T)37 : v"
                elif call.endswith("Pair"):
                    first = "first"
                    other = "next.Slice(6, x == 1 ? 0 : 3)"
                else:
                    first = "first"
                    other = "next"
                expr = f"System.MemoryExtensions.{method}<T>({first}, {other})"
                if method in ("SequenceEqual", "StartsWith", "EndsWith", "Contains"):
                    expr += " ? x ^ 23 : x ^ 19"
                yield prefix + call, (elem, writable, call, data + "\n        return " + expr + ";")
            if writable and elem not in ("Single",):
                stack = f"""
        T v = {value};
        Span<T> span = stackalloc T[5];
        span[1] = v; span[2] = default; span[3] = v; span[4] = default;
        ReadOnlySpan<T> tail = span.Slice(3, 2);
        return MemoryExtensions.SequenceCompareTo<T>(span.Slice(1, x == 1 ? 1 : 2), tail);"""
                yield prefix + "Stack", (elem, True, "SequenceCompareTo", stack)
        if elem not in FLOATS:
            yield elem + "Tiny", (elem, False, "SequenceEqual", f"""
        T[] a = new T[9], b = new T[9];
        a[5] = {value};
        b[4] = {value};
        a[3] = {value};
        int len = x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : x == int.MinValue ? 3 : 5;
        ReadOnlySpan<T> left = a;
        ReadOnlySpan<T> right = b;
        return MemoryExtensions.SequenceEqual<T>(left.Slice(2, len), right.Slice(1, len)) ? 19 : 23;""")
    for elem in FLOATS:
        yield elem + "Empty", (elem, False, "IndexOf", """
        ReadOnlySpan<T> empty = default;
        return MemoryExtensions.IndexOf<T>(empty, (T)x);""")
        yield elem + "Alias", (elem, False, "SequenceEqual", """
        T[] a = new T[12];
        a[3] = T.NaN;
        ReadOnlySpan<T> view = a;
        var x1 = view.Slice(2, 5);
        var x2 = view.Slice(x == 1 ? 3 : 2, 5);
        return MemoryExtensions.SequenceEqual<T>(x1, x2) ? 17 : 71;""")


CASES = dict(items())
ORACLE = r"""
    static void Row(string name, Converter<int, int> test) {
        Console.WriteLine(name + "\t" + string.Join("\t",
            Array.ConvertAll(new[] {0,1,-1,int.MinValue,int.MaxValue}, test)));
        var method = typeof(Entry).GetMethod(name)!;
        var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
        int count = 0;
        for (int i=0; i+4<bytes.Length; ++i) {
            if (bytes[i] != 0x28 || bytes[i+4] != 0x2B) continue;
            int raw = BitConverter.ToInt32(bytes,i+1);
            var called = method.Module.ResolveMethod(raw)!;
            if (called.DeclaringType != typeof(MemoryExtensions)) continue;
            var args = called.GetGenericArguments();
            if (args.Length != 1 || called.GetParameters().Length != 2) throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                $"{called.MetadataToken:X8}\t{called.Name}\t{args[0].Name}\t{Convert.ToHexString(bytes)}");
            ++count;
        }
        if (count != 1) throw new Exception(name);
    }
    public static void Main(string[] args) {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
"""


def source(writable=False):
    import re
    code = ["using System;", "public static class Entry {"]
    for name, (element, _, _, body) in CASES.items():
        if writable and not CASES[name][1]:
            continue
        code.append(f"    public static int {name}(int x) {{")
        code.append(re.sub(r"\bT\b", element, body))
        code.append("    }")
    code.append(ORACLE)
    if writable:
        code.append("        if (args.Length > 0) { OrderFixture.Emitter.Emit(args[0]); return; }")
    code.extend(f'        Row("{name}", {name});' for name in CASES if not writable or CASES[name][1])
    code.extend(["    }", "}"])
    if writable:
        code.append(Path(__file__).with_name("SpanOrderIL.cs").read_text(encoding="utf-8"))
    return "\n".join(code)


def prepare(out, writable=False, replay=None):
    assembly = "SpanOrderWritable" if writable else "SpanOrderClient"
    if replay:
        folder = replay / "caller"
        require((folder / (assembly + ".cs")).read_text(encoding="utf-8") == source(writable), "stale caller")
        dll = folder / "bin/Release/net10.0" / (assembly + ".dll")
        require((replay / "caller.sha256").read_text(encoding="ascii").strip() == digest(dll), "changed caller")
    else:
        dll = build(out / "caller", assembly, source(writable), "<OutputType>Exe</OutputType>" + PROJECT)
    (out / "caller.sha256").write_text(digest(dll) + "\n", encoding="ascii")
    dotnet = ["dotnet", "exec", "--fx-version", "10.0.14"]
    if writable:
        changed = out / "DirectSpan.dll"
        subprocess.run([*dotnet, dll, changed], check=True, timeout=240)
        dotnet.extend(["--runtimeconfig", dll.with_suffix(".runtimeconfig.json")])
        dll = changed
    oracle = subprocess.run([*dotnet, dll],
                            capture_output=True, timeout=240)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    oracle.check_returncode()
    rows = {}
    sites = {}
    for row in oracle.stdout.decode("ascii").splitlines():
        name, *values = row.split("\t")
        require(name not in rows and len(values) == 5, name)
        rows[name] = list(map(int, values))
    for row in oracle.stderr.decode("ascii").splitlines():
        name, method, position, raw, target, member, element, body = row.split("\t")
        elem, mutable, op, _ = CASES[name]
        pos = int(position[3:], 16)
        code = bytes.fromhex(body)
        require(name not in sites and elem == element and METHODS[op][int(writable)] == target, row)
        require(member == op.removesuffix("Pair").removesuffix("One"), name)
        require(code[pos:pos+5] == b"\x28" + int(raw, 16).to_bytes(4, "little"), name)
        sites[name] = method, position, raw, target, member, code
    require(list(rows) == list(sites) == [n for n in CASES if not writable or CASES[n][1]], "incomplete oracle")
    return dll, rows, sites


SERVICES = {
    "06004F37": "Intrinsics.Vector128::get_IsHardwareAccelerated",
    "060078A1": "Intrinsics.X86.Sse2::get_IsSupported",
    "06008110": "CompilerServices.RuntimeHelpers::IsBitwiseEquatable",
    "06008362": "CompilerServices.Unsafe::As",
    "06008363": "CompilerServices.Unsafe::Add",
    "06008364": "CompilerServices.Unsafe::Add",
    "06008366": "CompilerServices.Unsafe::Add",
    "06008367": "CompilerServices.Unsafe::AddByteOffset",
    "06008368": "CompilerServices.Unsafe::AreSame",
    "06008369": "CompilerServices.Unsafe::BitCast",
    "06008372": "CompilerServices.Unsafe::IsAddressLessThan",
    "06008379": "CompilerServices.Unsafe::ReadUnaligned",
}
EQUALITY = {
    "Boolean": ("06000DBF", "Byte"), "SByte": ("06000DBF", "Byte"),
    "Int16": ("06001609", "Int16"), "UInt16": ("06001609", "Int16"),
    "Int32": ("0600169B", "Int32"), "UInt32": ("0600169B", "Int32"),
    "Int64": ("0600172D", "Int64"), "UInt64": ("0600172D", "Int64"),
}


def verify_frames(dll, sites, trace, managed, selected):
    caller = digest(dll)
    direct = Counter()
    children = Counter()
    helpers = Counter()
    visits = Counter()
    stack = []
    for row in managed.read_text(encoding="ascii").splitlines():
        entry, image, body, il, raw, destination, target, owner, event = row.split("\t")
        name = entry.removeprefix("Entry::")
        if not stack and (image == CORE or not owner.startswith("System.MemoryExtensions::")):
            continue
        frame = (entry, image, body, il, raw, destination, target, owner)
        require(name in selected and destination == CORE, row)
        if event == "return":
            require(stack and stack.pop() == frame, row)
            continue
        if not stack:
            method, position, spec, token, member, _ = sites[name]
            require((image, body, il, raw, target, owner, event) ==
                    (caller, method, position, spec, token, "System.MemoryExtensions::" + member, "enter"), row)
            direct[name] += 1
        else:
            require((entry, image, body) == (stack[-1][0], CORE, stack[-1][6]), row)
            if event == "service":
                require(target in SERVICES and
                        owner == "System.Runtime." + SERVICES[target], row)
                helpers[owner] += 1
                continue
            if raw in ("0A00013C", "0A00077A"):
                member = "CompareTo" if raw == "0A00013C" else "Equals"
                elem = CASES[name][0]
                if body == "06001F0C":
                    elem = EQUALITY[elem][1]
                require(owner == f"System.{elem}::{member}", row)
                visits[owner] += 1
            if raw == "0A000135":
                token, elem = EQUALITY[CASES[name][0]]
                require(target == token and owner.startswith(f"System.{elem}::") and
                        owner.endswith(".op_Equality"), row)
                visits[name, raw] += 1
            if raw == "0A000986":
                require(target == "06001F16" and owner.endswith("::NegateIfNeeded"), row)
                visits[name, raw] += 1
            children[owner] += 1
        require(event == "enter", row)
        stack.append(frame)
    require(not stack and direct == Counter({n: len(INPUTS) for n in selected}), "unbalanced managed roots")
    calls = Counter(tuple(row) for row in trace)
    for name in selected:
        method, position, raw, token, member, _ = sites[name]
        if CASES[name][0] in EQUALITY and CASES[name][2] in ("IndexOf", "LastIndexOf", "Contains"):
            require(visits[name, "0A000135"], name + " missing integer equality")
            if member != "Contains":
                require(visits[name, "0A000986"] == visits[name, "0A000135"], name + " integer negation")
        entry = "Entry::" + name
        require(calls[entry, position, "28", raw, entry, method] == len(INPUTS), name)
        require(calls["System.MemoryExtensions::" + member, position, "20000", token, entry, method] == len(INPUTS), name)
        require(sum(row[4] == entry and row[5] == method and row[1] == position for row in trace)
                == len(INPUTS) * 2, name + " duplicate dispatch")
    for element in NUMBERS:
        if element + "ReadSequenceCompareTo" in selected or element + "WriteSequenceCompareTo" in selected:
            require(visits[f"System.{element}::CompareTo"], element)
        if element + "ReadStartsWithOne" in selected:
            require(visits[f"System.{element}::Equals"], element)
    for element in FLOATS:
        if element + "WriteIndexOf" in selected:
            require(visits[f"System.{element}::Equals"] and children[f"System.{element}::IsNaN"], element)
    print(managed.stem, "roots", direct.total(), "targets", len({sites[n][3] for n in selected}),
          "children", children.total(), "constrained", visits.total(), "services", helpers.total())


def check(hosts, out, label, images, dll, rows, sites, route):
    actual, trace, managed = invoke(hosts, out, label, images, dll, rows)
    good = {}
    rejected = set()
    for name, values in rows.items():
        legacy = route == "legacy" and CASES[name][0] == "Int32"
        reject = route == "reject" or route == "legacy" and not legacy
        expected = answers(name, values, "reject" if reject else "managed")
        require([actual[name, x] for x in INPUTS] == expected, f"{label} {name} mismatch")
        if reject:
            rejected.add("Entry::" + name)
        elif not legacy:
            good[name] = values
    require(not any(row[4] in rejected for row in trace), label + " bad dispatch")
    require(not any(r.split("\t")[0] in rejected for r in managed.read_text().splitlines()), label + " bad frames")
    verify_frames(dll, sites, trace, managed, good)
    print(label, "rows", len(actual), "statuses", dict(Counter(code for _, code in actual.values())))


def crossed(hosts, out, images, dll, rows, sites, writable):
    view = "Write" if writable else "Read"
    changes = [
        ("UInt64", "Int64", "SequenceCompareTo", "SequenceCompareTo"),
        ("Boolean", "SByte", "SequenceCompareTo", "SequenceCompareTo"),
        ("Int16", "UInt16", "SequenceCompareTo", "SequenceCompareTo"),
        ("Double", "Single", "IndexOf", "IndexOf"),
        ("Double", "Double", "IndexOfPair", "IndexOf"),
        ("Single", "Single", "LastIndexOf", "LastIndexOfPair"),
    ]
    data = bytearray(dll.read_bytes())
    names = []
    for source_type, target_type, source, target in changes:
        name = source_type + view + source
        _, position, _, _, _, code = sites[name]
        raw = sites[target_type + view + target][2]
        require(data.count(code) == 1, name + " ambiguous body")
        offset = data.index(code) + int(position[3:], 16) + 1
        data[offset:offset + 4] = int(raw, 16).to_bytes(4, "little")
        names.append(name)
    mutant = out / "Crossed.dll"
    mutant.write_bytes(data)
    witness = "Int32WriteStack"
    actual, trace, managed = invoke(hosts, out, "crossed", images, mutant,
                                    {n: rows[n] for n in [*names, witness]})
    for name in names:
        expected = [(sentinel, 3) for sentinel, _ in answers(name, rows[name], "reject")]
        require([actual[name, x] for x in INPUTS] == expected, f"crossed {name}")
    require([actual[witness, x] for x in INPUTS] == answers(witness, rows[witness], "managed"), witness)
    require(all(row[4] == "Entry::" + witness for row in trace), "crossed dispatch")
    require(all(row.startswith("Entry::" + witness + "\t") for row in managed.read_text().splitlines()),
            "crossed frames")
    verify_frames(mutant, sites, trace, managed, {witness})
    print("crossed", len(names) * len(INPUTS), "invalid IL rows rejected before execution")


def run(hosts, before, runtime, out, dll, rows, sites, writable):
    memory = runtime / "System.Memory.dll"
    require(digest(memory) == MEMORY, "System.Memory mismatch")
    facade, core = framework(runtime)
    images = [memory, facade, core]
    if before:
        check(before, out, "before", images, dll, rows, sites, "legacy")
    check(hosts, out, "complete", images, dll, rows, sites, "managed")
    check(hosts, out, "reversed", list(reversed(images)), dll, rows, sites, "managed")
    check(hosts, out, "no-memory", [facade, core], dll, rows, sites, "legacy")
    check(hosts, out, "no-core", [memory, facade], dll, rows, sites, "reject")
    check(hosts, out, "no-runtime", [memory, core], dll, rows, sites, "reject")
    crossed(hosts, out, images, dll, rows, sites, writable)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "before", "runtime", "out", "replay"):
        parser.add_argument("--" + option, type=Path, required=option in ("hosts", "runtime", "out"))
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    for writable in (False, True):
        out = args.out / ("writable" if writable else "readonly")
        out.mkdir()
        replay = args.replay / out.name if args.replay else None
        run(args.hosts, args.before, args.runtime, out, *prepare(out, writable, replay), writable)
    print("PASS linked MemoryExtensions")


if __name__ == "__main__":
    main()
