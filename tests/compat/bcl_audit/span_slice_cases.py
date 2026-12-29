"""Check real Slice IL, private constructors and managed bounds failures.

At the checkout root with Python 3.11+, SDK 10.0.403 and Windows x64 10.0.14:
python -B tests/compat/bcl_audit/span_slice_cases.py --hosts NEW --runtime FX --out DIR [--before OLD]
OLD is a batch-33 or batch-34 two-host build. Add --legacy-element when NEW
predates batch 40 and the Box method still has a native element constructor.
The Microsoft process supplies
only the oracle, IL body and closed identities. Errors exit nonzero.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


RO = "System.ReadOnlySpan`1"
RW = "System.Span`1"
TARGETS = {
    "06001CE9": (RO, 1), "06001CEA": (RO, 2),
    "06001E8B": (RW, 1), "06001E8C": (RW, 2),
}
CTOR = {RO: ("0A000819", "06001CD8"), RW: ("0A000764", "06001E78")}


def slice_events(entry, client, method, il, raw, token, failure=False):
    """Ordered audit subtree for .NET 10.0.14. Only the two VM services skip IL."""
    owner, arity = TARGETS[token]
    root = [entry, client, method, il, raw, CORE, token, owner + "::Slice"]
    if failure:
        name = "System.ThrowHelper::ThrowArgumentOutOfRangeException"
        offset = "IL_0009" if arity == 1 else "IL_000E"
        helper = [entry, CORE, token, offset, "0600244A", CORE, "0600244A", name]
        return [root + ["enter"], helper + ["enter"],
                [entry, CORE, "0600244A", "IL_0000", "06000C9E", CORE, "06000C9E",
                 "System.ArgumentOutOfRangeException::.ctor", "service"],
                [entry, CORE, "0600244A", "IL_0005", "00000000", CORE, "0600244A", name, "throw"],
                helper + ["unwind"], root + ["unwind"]]
    add, construct = ("IL_0016", "IL_0023") if arity == 1 else ("IL_001B", "IL_0021")
    member, ctor = CTOR[owner]
    child = [entry, CORE, token, construct, member, CORE, ctor, owner + "::.ctor"]
    return [root + ["enter"],
            [entry, CORE, token, add, "2B0004B3", CORE, "06008364",
             "System.Runtime.CompilerServices.Unsafe::Add", "service"],
            child + ["enter"], child + ["return"], root + ["return"]]


# Keep callers in explicit order. Test the two valid starts 0/1 before
# negative, Int32.MinValue and Int32.MaxValue in the standard host order.
CASES = {
    "Array": ("Span<int>", "12", """
        int[] a = new int[6];
        Span<int> s = a;
        Span<int> part = s.Slice(1).Slice(1, 3);
        part[x & 1] = x ^ 113;
        return a[2 + (x & 1)];"""),
    "Stack": ("Span<int>", "2", """
        Span<int> s = stackalloc int[5];
        Span<int> part = s.Slice(2, 2);
        part[x & 1] = x ^ 235;
        return s[2 + (x & 1)];"""),
    "ReadStack": ("ReadOnlySpan<int>", "2", """
        Span<int> a = stackalloc int[] {x, x ^ 77, ~x};
        ReadOnlySpan<int> s = a;
        ReadOnlySpan<int> part = s.Slice(1, 2);
        a[2] = x ^ 39;
        return part[x & 1];"""),
    "Bytes": ("Span<byte>", "21", """
        Span<byte> s = stackalloc byte[8];
        s.Slice(3, 4).Slice(2)[x & 1] = (byte)x;
        return s[5 + (x & 1)];"""),
    "Chars": ("ReadOnlySpan<char>", "12", r"""
        ReadOnlySpan<char> s = "X\uD800\0\uFFFFY".AsSpan();
        return s.Slice(1).Slice(0, 3)[x & 1];"""),
    "Float": ("Span<float>", "2", """
        var a = new float[4];
        Span<float> s = a;
        Span<float> b = s.Slice(1, 2);
        GC.Collect();
        b[x & 1] = 47f;
        return (int)a[1 + (x & 1)] ^ x;"""),
    "Objects": ("ReadOnlySpan<object>", "2", """
        var a = new string[4];
        ReadOnlySpan<string> strings = a;
        var objects = ReadOnlySpan<object>.CastUp<string>(strings);
        var b = objects.Slice(1, 2);
        a[2] = "kept";
        GC.Collect();
        return b[1] == (object)a[2] ? x ^ 43 : x;"""),
    "Tasks": ("ReadOnlySpan<Task<int>>", "1", """
        ReadOnlySpan<Task<int>> s = new Task<int>[] {Task.FromResult(7), Task.FromResult(x)};
        var b = s.Slice(1);
        GC.Collect();
        return b[0].Result;"""),
    "Empty": ("Span<int>", "12", """
        Span<int> s = stackalloc int[3];
        return s.Slice(3).Slice(0, 0).IsEmpty ? x ^ 5 : x;"""),
    "Default": ("ReadOnlySpan<string>", "21", """
        ReadOnlySpan<string> s = default;
        return s.Slice(0, 0).Slice(0).Length ^ x;"""),
    "Range": ("Span<Range>", "12", """
        Span<Range> s = new Range[4];
        return s.Slice(1).Slice(2, 0).Length ^ x;"""),
    "StaticUInt": ("ReadOnlySpan<uint>", "21", """
        ReadOnlySpan<uint> s = [1u, 2u, 3u, 4u, 0x80000000u];
        return (int)s.Slice(1, 3).Slice(1)[x & 1];"""),
    "StaticByte": ("ReadOnlySpan<byte>", "21", """
        ReadOnlySpan<byte> s = "tesT"u8;
        return s.Slice(1, 3).Slice(1)[x & 1];"""),
    "Box": ("Span<int>", "12", """
        object box = x;
        ref int r = ref System.Runtime.CompilerServices.Unsafe.Unbox<int>(box);
        Span<int> s = new Span<int>(ref r);
        s.Slice(0)[0] = x + 3;
        return (int)box ^ s.Slice(1, 0).Length;"""),
    "ErrorInfo": ("Span<int>", "1", """
        Span<int> s = stackalloc int[2];
        try { return s.Slice(-1).Length; }
        catch (ArgumentOutOfRangeException e)
        {
            return e.HResult ^ (e.ParamName == null ? e.Message.Length : x);
        }"""),
    "Start": ("ReadOnlySpan<int>", "1", """
        ReadOnlySpan<int> s = new int[] {x, ~x};
        try { return s.Slice(x).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 17; }"""),
    "Length": ("Span<int>", "2", """
        Span<int> s = stackalloc int[3];
        try { return s.Slice(2, x).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 37; }"""),
    "Both": ("ReadOnlySpan<byte>", "2", """
        ReadOnlySpan<byte> s = stackalloc byte[2];
        try { return s.Slice(x, x).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 53; }"""),
    "Writable": ("Span<byte>", "1", """
        Span<byte> s = stackalloc byte[2];
        try { return s.Slice(x).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 67; }"""),
}
FAULTS = {"Start", "Length", "Both", "Writable"}
LEGACY = {
    "int": ("10016", "00000000"), "byte": ("10087", "00040000"),
    "char": ("10094", "00000006"), "float": ("10114", "00000005"),
    "string": ("100AC", "00000006"), "object": ("100AC", "00000006"),
    "Task<int>": ("100DB", "00000005"), "Range": ("100AB", "0000000A"),
}


def source():
    rows, methods = [], []
    for name, (receiver, _, body) in CASES.items():
        methods.append(f"    public static int {name}(int x)\n    {{{body}\n    }}")
        rows.append(f"        Row(nameof({name}), {name}, typeof({receiver}));")
    oracle = r"""
    private static void Row(string name, Converter<int, int> invoke, Type receiver)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", System.Array.ConvertAll(inputs, invoke)));
        var method = invoke.Method;
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i < il.Length;)
        {
            int start = i;
            int code = il[i++];
            if (code == 0xfe) code = 0xfe00 | il[i++];
            OpCode op = default;
            foreach (FieldInfo field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
            {
                if (field.GetValue(null) is OpCode item && (ushort)item.Value == code)
                {
                    op = item;
                    break;
                }
            }
            if (op.Size == 0) throw new Exception(name);
            if (op == OpCodes.Call)
            {
                int raw = BitConverter.ToInt32(il, i);
                var target = method.Module.ResolveMethod(raw);
                if (target.Name == "Slice")
                {
                    if (target.DeclaringType != receiver || target.IsStatic ||
                        ((MethodInfo)target).ReturnType != receiver) throw new Exception(name);
                    foreach (var parameter in target.GetParameters())
                        if (parameter.ParameterType != typeof(int)) throw new Exception(name);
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
    return "\n".join(["using System;", "using System.Threading.Tasks;", "using System.Reflection;",
                      "using System.Reflection.Emit;", "public static class Entry", "{", *methods, oracle,
                      *rows, "    }", "}"])


def prepare(out):
    dll = build(out / "caller", "SliceCases", source(), "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                            capture_output=True, timeout=120)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    oracle.check_returncode()
    rows, calls = {}, defaultdict(list)
    for line in oracle.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "reference row")
        rows[name] = list(map(int, values))
    for line in oracle.stderr.decode("ascii").splitlines():
        name, method, il, raw, token, hex_il = line.split("\t")
        view, arities, _ = CASES[name]
        owner = RO if view.startswith("ReadOnlySpan") else RW
        position = len(calls[name])
        require(position < len(arities) and TARGETS[token] == (owner, int(arities[position])), "wrong overload")
        offset = int(il[3:], 16)
        code = bytes.fromhex(hex_il)
        require(code[offset:offset + 5] == b"\x28" + int(raw, 16).to_bytes(4, "little") and raw.startswith("0A"),
                "wrong Slice instruction")
        calls[name].append((method, il, raw, token, code))
    require(list(rows) == list(calls) == list(CASES) and
            all(len(calls[name]) == len(item[1]) for name, item in CASES.items()), "corpus drift")
    return dll, rows, calls


def check(hosts, out, label, images, dll, rows, sites, rejected=None, legacy_element=False):
    actual, dispatch, trace = invoke(hosts, out, label, images, dll, rows)
    client = digest(dll)
    legacy = label in ("before", "no-facade", "absent")
    expected = []
    for name, values in rows.items():
        entry = "Entry::" + name
        lines = [row for row in dispatch if row[4] == entry]
        missing_element = name == "Box" and label in ("no-facade", "absent") and not legacy_element
        if label == "no-core" or name == rejected or (legacy and name == "StaticUInt") or missing_element:
            status = 3 if name == rejected else 5
            wanted = [(value, status) for value, _ in answers(name, values, "reject")]
            require([actual[name, x] for x in INPUTS] == wanted and not lines, f"{name} rejected method ran")
            continue
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], f"{label}/{name} values")
        offsets = {site[1] for site in sites[name]}
        chosen = [line for line in lines if line[1] in offsets]
        require(len(chosen) == len(INPUTS) * len(offsets) * 2, f"{label}/{name} dispatch count")
        for i in range(len(chosen) // 2):
            case, position = divmod(i, len(offsets))
            method, il, raw, token, _ = sites[name][position]
            call, result = chosen[2 * i:2 * i + 2]
            require(call == [entry, il, "28", raw, entry, method], f"{label}/{name} wrong call")
            if legacy:
                element = CASES[name][0].partition("<")[2][:-1]
                require(result == [entry, il, *LEGACY[element], entry, method], f"{name} wrong prior handler")
                continue
            fault = name == "ErrorInfo" or (name in FAULTS and case >= 2)
            target = TARGETS[token][0] + "::Slice"
            require(result == [target, il, "20001" if fault else "20000", token, entry, method],
                    f"{name} wrong Slice target")
            expected.extend(slice_events(entry, client, method, il, raw, token, fault))
    # Extract each subtree independently. Indexing and Length checks have
    # separate tests. A changed constructor or missing ThrowHelper must fail.
    observed = []
    active = False
    if label in ("no-core", "no-facade", "absent"):
        require(not trace.read_bytes(), f"{label} entered IL with no complete dependency chain")
    for line in trace.read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        if row[1] == client and row[7].endswith("::Slice"):
            require(active == (row[-1] != "enter"), "unbalanced Slice")
            active = not active
            observed.append(row)
        elif active:
            observed.append(row)
        if rejected:
            require(row[0] != "Entry::" + rejected, "rejected method entered IL")
    require(observed == expected and not active, f"{label} wrong Slice subtree")
    print("PASS", label, len(actual), "rows", len(expected), "Slice subtree events", flush=True)


def run(hosts, runtime, out, before, legacy_element=False):
    images = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites = prepare(out)
    if before:
        check(before, out, "before", images, caller, rows, sites)
    check(hosts, out, "full", images, caller, rows, sites)
    check(hosts, out, "no-core", images[:1], caller, rows, sites)
    check(hosts, out, "no-facade", images[1:], caller, rows, sites, legacy_element=legacy_element)
    check(hosts, out, "absent", [], caller, rows, sites, legacy_element=legacy_element)
    original = caller.read_bytes()
    # A structurally valid span-returning member with equal arity on another
    # closed type must not authorize a writable view of the original storage.
    for name, other in (("ReadStack", "Stack"), ("Stack", "ReadStack"), ("Objects", "ReadStack")):
        _, il, _, token, body = sites[name][0]
        offset = int(il[3:], 16) + 1
        new = sites[other][0]
        require(TARGETS[token][1] == TARGETS[new[3]][1] and original.count(body) == 1, "mutation site drift")
        raw = int(new[2], 16).to_bytes(4, "little")
        mutated = out / (name + ".dll")
        mutated.write_bytes(original.replace(body, body[:offset] + raw + body[offset + 4:]))
        check(hosts, out, "cross-" + name, images, mutated, {name: rows[name], "Empty": rows["Empty"]}, sites, name)
    check(hosts, out, "restored", images[::-1], caller, rows, sites)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--legacy-element", action="store_true")
    args = parser.parse_args()
    run(args.hosts, args.runtime, args.out, args.before, args.legacy_element)
