"""Verify writable Span element references and their actual CoreLib call trees.

From the checkout root with SDK 10.0.403, .NET 10.0.14 x64 and Python 3.11+:
python -B tests/compat/bcl_audit/span_writable_cases.py --hosts NEW --runtime FX --out DIR [--before OLD]
OLD is a batch-35 two-host build. Only the reference process supplies the
oracle and caller metadata. All mismatches exit nonzero.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from char_byte_tables import ITEM, helper_events
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework
from span_slice_cases import RO, RW


WRITABLE = "06001E79"
NATIVE = {
    "Byte": ("10087", "000D0000"), "Char": ("10094", "00000007"),
    "Int32": ("10006", "00000000"), "Single": ("10114", "00000004"),
}


def writable_events(entry, client, method, il, raw, failure=False):
    """The two Item definitions call the same helper at the same IL offset."""
    root = [entry, client, method, il, raw, CORE, WRITABLE, RW + "::get_Item"]
    children = helper_events(entry, failure)
    for child in children:
        if child[2] == ITEM:
            child[2] = WRITABLE
    return [root + ["enter"], *children, root + ["unwind" if failure else "return"]]


# The optional read-only control supplies a same-element MemberRef. The
# reference result, definition and raw call operands are taken from the DLL.
CASES = {
    "Array": ("Int32", 1, """
        int[] a = new int[5];
        Span<int> s = a;
        ref int cell = ref s.Slice(1).Slice(1, 3)[x & 1];
        GC.Collect();
        cell = x ^ 31;
        return a[2 + (x & 1)];"""),
    "Stack": ("Int32", 2, """
        Span<int> s = stackalloc int[7];
        var t = s.Slice(2, 4).Slice(1);
        t[x & 1] = x ^ 113;
        return s[3 + (x & 1)];"""),
    "Bytes": ("Byte", 2, """
        Span<byte> s = stackalloc byte[8];
        s.Slice(1).Slice(2, 4)[x & 1] = (byte)x;
        return s[3 + (x & 1)];"""),
    "Chars": ("Char", 1, """
        var a = new char[4];
        Span<char> s = a;
        s.Slice(1)[1] = (char)(x ^ 0xd800);
        return a[2];"""),
    "Float": ("Single", 1, """
        var a = new float[4];
        Span<float> s = a;
        ref float cell = ref s.Slice(1, 2)[x & 1];
        GC.Collect();
        cell = 79f;
        return (int)a[1 + (x & 1)] ^ x;"""),
    "Readonly": ("Int32", 1, """
        ReadOnlySpan<int> s = new int[] { x, ~x };
        return s[x & 1];"""),
    "Bounds": ("Int32", 1, """
        Span<int> s = stackalloc int[6];
        try { s.Slice(3, 2)[x] = x ^ 103; return x; }
        catch (IndexOutOfRangeException) { return x ^ 89; }"""),
    "Empty": ("Byte", 1, """
        Span<byte> s = stackalloc byte[2];
        try { return s.Slice(2)[x]; }
        catch (IndexOutOfRangeException) { return x ^ 59; }"""),
    "Default": ("Int32", 1, """
        Span<int> s = default;
        try { return s[x]; }
        catch (IndexOutOfRangeException) { return x ^ 71; }"""),
}


def source():
    rows, methods = [], []
    for name, (element, _, body) in CASES.items():
        owner = "ReadOnlySpan" if name == "Readonly" else "Span"
        methods.append(f"    public static int {name}(int x)\n    {{{body}\n    }}")
        rows.append(f"        Row(nameof({name}), {name}, typeof({owner}<{element}>));")
    oracle = r"""
    private static void Row(string name, Converter<int, int> invoke, Type receiver)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", System.Array.ConvertAll(inputs, invoke)));
        var Codes = new Dictionary<int, OpCode>();
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
            if (field.GetValue(null) is OpCode op) Codes[(ushort)op.Value] = op;
        var method = invoke.Method;
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i < il.Length;)
        {
            int start = i;
            int code = il[i++];
            if (code == 0xfe) code = 0xfe00 | il[i++];
            var op = Codes[code];
            if (op == OpCodes.Call)
            {
                int raw = BitConverter.ToInt32(il, i);
                var target = method.Module.ResolveMethod(raw);
                if (target.Name == "get_Item")
                {
                    if (target.DeclaringType != receiver || target.IsStatic ||
                        target.GetParameters() is not [{ParameterType: var p}] || p != typeof(int) ||
                        ((MethodInfo)target).ReturnType != receiver.GetGenericArguments()[0].MakeByRefType()) throw new Exception(name);
                    Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{start:X4}\t{raw:X8}" +
                                            $"\t{target.MetadataToken:X8}\t{Convert.ToHexString(il)}");
                }
            }
            i += op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => 4 + 4 * BitConverter.ToInt32(il, i),
                _ => 4
            };
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
"""
    return "\n".join(["using System;", "using System.Collections.Generic;", "using System.Reflection;",
                      "using System.Reflection.Emit;", "public static class Entry", "{", *methods, oracle,
                      *rows, "    }", "}"])


def prepare(out):
    dll = build(out / "caller", "WritableCases", source(), "<OutputType>Exe</OutputType>" + PROJECT)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll], capture_output=True, timeout=120)
    (out / "reference.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_bytes(ref.stderr)
    ref.check_returncode()
    rows, sites = {}, defaultdict(list)
    for line in ref.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "reference row")
        rows[name] = list(map(int, values))
    for line in ref.stderr.decode("ascii").splitlines():
        name, method, il, raw, token, body = line.split("\t")
        code = bytes.fromhex(body)
        offset = int(il[3:], 16)
        require(token == (ITEM if name == "Readonly" else WRITABLE) and raw.startswith("0A") and
                code[offset:offset + 5] == b"\x28" + int(raw, 16).to_bytes(4, "little"), "wrong Item MemberRef")
        sites[name].append((method, il, raw, token, code))
    require(list(rows) == list(sites) == list(CASES) and
            all(len(sites[name]) == c[1] for name, c in CASES.items()), "wrong Item site counts")
    return dll, rows, sites


def check(hosts, out, label, images, dll, rows, sites, rejected=None):
    results, dispatch, trace = invoke(hosts, out, label, images, dll, rows)
    client = digest(dll)
    expected = []
    for name, values in rows.items():
        entry = "Entry::" + name
        lines = [row for row in dispatch if row[4] == entry]
        if label == "no-core" or name == rejected:
            status = 3 if name == rejected else 5
            wanted = [(value, status) for value, _ in answers(name, values, "reject")]
            require([results[name, x] for x in INPUTS] == wanted and not lines, f"{name} rejected method ran")
            continue
        require([results[name, x] for x in INPUTS] == [(v, 0) for v in values], f"{label}/{name} values")
        offsets = {site[1] for site in sites[name]}
        selected = [line for line in lines if line[1] in offsets]
        projected = []
        for x in INPUTS:
            for method, il, raw, token, _ in sites[name]:
                projected.append([entry, il, "28", raw, entry, method])
                if label in ("no-facade", "absent") or (label == "before" and token == WRITABLE):
                    projected.append([entry, il, *NATIVE[CASES[name][0]], entry, method])
                    continue
                fault = name in ("Empty", "Default") or (name == "Bounds" and x not in (0, 1))
                target = (RW if token == WRITABLE else RO) + "::get_Item"
                projected.append([target, il, "20001" if fault else "20000", token, entry, method])
                if token == WRITABLE:
                    expected.extend(writable_events(entry, client, method, il, raw, fault))
                else:
                    root = [entry, client, method, il, raw, CORE, ITEM, target]
                    expected.extend([root + ["enter"], *helper_events(entry, False), root + ["return"]])
        require(selected == projected, f"{label}/{name} dispatch")
    if label in ("no-core", "no-facade", "absent"):
        require(not trace.read_bytes(), f"{label} entered IL without complete dependencies")
    if label == "no-core":
        log = (out / (label + ".priority_plain.log")).read_bytes()
        require(log.count(b"assembly: missing identity") == len(rows) * len(INPUTS), "wrong missing-CoreLib failure")
    observed, active = [], False
    for line in trace.read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        if row[1] == client and row[7].endswith("::get_Item"):
            require(active == (row[-1] != "enter"), "unbalanced Item")
            active = not active
            observed.append(row)
        elif active:
            observed.append(row)
        if rejected:
            require(row[0] != "Entry::" + rejected, "rejected method entered IL")
    require(observed == expected and not active, f"{label} wrong Item tree")
    print("PASS", label, len(results), "rows", len(expected), "Item subtree events", flush=True)


def run(hosts, runtime, out, before):
    images = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites = prepare(out)
    if before:
        check(before, out, "before", images, caller, rows, sites)
    check(hosts, out, "full", images, caller, rows, sites)
    check(hosts, out, "no-core", images[:1], caller, rows, sites)
    check(hosts, out, "no-facade", images[1:], caller, rows, sites)
    check(hosts, out, "absent", [], caller, rows, sites)
    original = caller.read_bytes()
    for name, other in (("Readonly", "Stack"), ("Stack", "Readonly"), ("Bytes", "Chars"), ("Float", "Stack")):
        _, il, _, _, body = sites[name][0]
        offset = int(il[3:], 16) + 1
        raw = int(sites[other][0][2], 16).to_bytes(4, "little")
        require(original.count(body) == 1 and raw != body[offset:offset + 4], "mutation site drift")
        mutated = out / (name + ".dll")
        mutated.write_bytes(original.replace(body, body[:offset] + raw + body[offset + 4:]))
        check(hosts, out, "cross-" + name, images, mutated, {name: rows[name], "Array": rows["Array"]}, sites, name)
    check(hosts, out, "restored", images[::-1], caller, rows, sites)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    run(args.hosts, args.runtime, args.out, args.before)
