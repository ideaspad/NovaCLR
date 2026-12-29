"""Compare both NovaCLR hosts with the SDK 10.0.403 / runtime 10.0.14 oracle.

From the checkout root, run
python -B tests/compat/bcl_audit/span_element_cases.py --hosts NEW --runtime FX --out NEW_DIR [--before OLD]
OLD uses SpanOperation/0x47. The fixture checks physical opcodes, closed owners,
signatures and the actual managed events at each site. All mismatches exit nonzero.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


RW = "System.Span`1"
RO = "System.ReadOnlySpan`1"
DEFS = {RW: "06001E77", RO: "06001CD7"}
OLD = ["1005F", "00000047"]
CASES = {
    "ArrayWrite": (RW, "Int32", """
        int[] a = new int[4];
        Span<int> s = new(ref a[2]);
        s[0] = x ^ 47;
        return a[2] ^ s.Length;"""),
    "ArrayRead": (RO, "Int32", """
        int[] a = new int[4];
        ReadOnlySpan<int> s = new(in a[1]);
        a[1] = x ^ 51;
        return s[0] ^ s.Length;"""),
    "BlockWrite": (RW, "Byte", """
        Span<byte> block = stackalloc byte[8];
        Span<byte> s = new(ref block[7]);
        s[0] = (byte)(x ^ 73);
        return block[7] ^ s.Length;"""),
    "BlockRead": (RO, "Byte", """
        Span<byte> block = stackalloc byte[9];
        ReadOnlySpan<byte> s = new(in block[5]);
        block[5] = (byte)(x ^ 17);
        return s[0] ^ s.Length;"""),
    "BoxWrite": (RW, "Int32", """
        object box = x;
        Span<int> s = new(ref Unsafe.Unbox<int>(box));
        GC.Collect();
        s[0] = x + 27;
        return (int)box ^ s.Length;"""),
    "BoxRead": (RO, "Int32", """
        object box = x;
        ReadOnlySpan<int> s = new(in Unsafe.Unbox<int>(box));
        Unsafe.Unbox<int>(box) = x ^ 87;
        GC.Collect();
        return s[0] ^ s.Length;"""),
    "ReadonlyByte": (RO, "Byte", """
        byte[] a = new byte[3];
        ReadOnlySpan<byte> prior = a;
        ReadOnlySpan<byte> s = new(in prior[2]);
        a[2] = (byte)(x ^ 97);
        return s[0] ^ s.Length;"""),
    "ReadonlyWord": (RO, "Int32", """
        int[] a = new int[3];
        ReadOnlySpan<int> prior = a;
        ReadOnlySpan<int> s = new(in prior[2]);
        a[2] = x ^ 43;
        return s[0] ^ s.Length;"""),
    "ByteArray": (RW, "Byte", """
        byte[] a = new byte[4];
        Span<byte> s = new(ref a[1]);
        GC.Collect();
        s[0] = (byte)(x ^ 37);
        return a[1] ^ s.Length;"""),
    "Bounds": (RO, "Int32", """
        int[] a = new int[4];
        ReadOnlySpan<int> s = new(in a[1]);
        try { return s[1]; }
        catch (IndexOutOfRangeException) { return x ^ 67; }"""),
    # Only the view survives into the collections. Neither an array local
    # nor a boxed-object local can keep these backing stores alive.
    "TemporaryWord": (RW, "Int32", """
        Span<int> s = new(ref (new int[] { x, x ^ 93 })[1]);
        GC.Collect();
        s[0] ^= 1;
        GC.Collect();
        return s[0];"""),
    "TemporaryBox": (RO, "Int32", """
        ReadOnlySpan<int> s = new(in Unsafe.Unbox<int>(x));
        GC.Collect();
        GC.Collect();
        return s[0] ^ 91;"""),
    "TemporaryBytes": (RW, "Byte", """
        Span<byte> s = new(ref (new byte[4])[3]);
        GC.Collect();
        s[0] = (byte)(x ^ 57);
        GC.Collect();
        return s[0];"""),
    "TemporaryReadBytes": (RO, "Byte", """
        ReadOnlySpan<byte> s = new(in (new byte[] { 10, (byte)x })[1]);
        GC.Collect();
        GC.Collect();
        return s[0] ^ 29;"""),
}


def source():
    methods, rows = [], []
    for name, (_, _, body) in CASES.items():
        methods.append(f"    public static int {name}(int x)\n    {{{body}\n    }}")
        rows.append(f"        Row(nameof({name}), {name});")
    oracle = r"""
    static void Row(string name, Converter<int, int> invoke)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, invoke)));
        var source = invoke.Method;
        byte[] il = source.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i < il.Length;)
        {
            int start = i;
            int code = il[i++];
            if (code == 0xfe) code = 0xfe00 | il[i++];
            OpCode op = default;
            foreach (FieldInfo field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
                if (field.GetValue(null) is OpCode item && (ushort)item.Value == code) { op = item; break; }
            if (op.Size == 0) throw new Exception(name);
            if (op == OpCodes.Call || op == OpCodes.Newobj)
            {
                int raw = BitConverter.ToInt32(il, i);
                var target = source.Module.ResolveMethod(raw);
                if (target.IsConstructor && target.DeclaringType.IsGenericType &&
                    target.GetParameters() is [var p] && p.ParameterType.IsByRef)
                {
                    var type = target.DeclaringType;
                    var arg = type.GetGenericArguments()[0];
                    if (p.ParameterType != arg.MakeByRefType()) throw new Exception(name);
                    Console.Error.WriteLine($"{name}\t{source.MetadataToken:X8}\tIL_{start:X4}\t{raw:X8}" +
                        $"\t{target.MetadataToken:X8}\t{type.GetGenericTypeDefinition().FullName}\t{arg.Name}" +
                        $"\t{Convert.ToHexString(source.Module.ResolveSignature(raw))}\t{Convert.ToHexString(il)}");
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
    return "\n".join(["using System;", "using System.Runtime.CompilerServices;", "using System.Reflection;",
                      "using System.Reflection.Emit;", "public static class Entry", "{", *methods, oracle,
                      *rows, "    }", "}"])


def prepare(out):
    dll = build(out / "caller", "SpanElement", source(), "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll], capture_output=True, timeout=120)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    oracle.check_returncode()
    rows, sites = {}, {}
    for line in oracle.stdout.decode("ascii").splitlines():
        entry, name, *values = line.split("\t")
        require(entry == "Entry" and name not in rows and len(values) == len(INPUTS), "reference row")
        rows[name] = list(map(int, values))
    for line in oracle.stderr.decode("ascii").splitlines():
        name, method, il, raw, token, owner, element, sig, body = line.split("\t")
        code = bytes.fromhex(body)
        index = int(il[3:], 16)
        require(name not in sites and (owner, element) == CASES[name][:2] and token == DEFS[owner] and
                raw.startswith("0A") and sig == "200101101300", "wrong constructor identity")
        require(code[index] in (0x28, 0x73) and
                code[index+1:index+5] == int(raw, 16).to_bytes(4, "little"), "wrong constructor operand")
        sites[name] = method, il, raw, token, owner, code
    require(list(rows) == list(sites) == list(CASES), "constructor corpus drift")
    return dll, rows, sites



def events(entry, client, method, il, raw, owner):
    token = DEFS[owner]
    root = [entry, client, method, il, raw, CORE, token, owner + "::.ctor"]
    yield root + ["enter"]
    if owner == RO:
        yield [entry, CORE, token, "IL_0002", "2B0004B5", CORE, "06008380",
               "System.Runtime.CompilerServices.Unsafe::AsRef", "service"]
    yield root + ["return"]


def check(hosts, out, label, images, dll, rows, sites, rejected=None):
    rejected = rejected or {}
    actual, dispatch, trace = invoke(hosts, out, label, images, dll, rows)
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    client = digest(dll)
    legacy = label == "before"
    expected, observed = [], []
    for name, values in rows.items():
        entry = "Entry::" + name
        method, il, raw, token, owner, body = sites[name]
        lines = [line for line in dispatch if line[4] == entry]
        if name in rejected:
            wanted = [(value, rejected[name]) for value, _ in answers(name, values, "reject")]
            require([actual[name, x] for x in INPUTS] == wanted and not lines, f"{label}/{name} rejection")
            # These four methods reach the constructor before any other external
            # call. Mutants run with both dependencies and must fail at the edit.
            if label.startswith("cross-") or name in {"ArrayWrite", "ArrayRead", "ByteArray", "Bounds"}:
                require(log.count(f"invoke: 0x{method} {il}:") == len(INPUTS), f"{label}/{name} wrong failure site")
            continue
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], f"{label}/{name} values")
        opcode = f"{body[int(il[3:], 16)]:02X}"
        source = [entry, il, opcode, raw, entry, method]
        target = ([entry, il, *OLD, entry, method] if legacy else
                  [owner + "::.ctor", il, "20000", token, entry, method])
        require([line for line in lines if line[1] == il] == [source, target] * len(INPUTS),
                f"{label}/{name} dispatch")
        if name.startswith("Temporary"):
            # The pinned typed GC.Collect handler must run twice after each
            # construction. Value equality alone could miss skipped collections.
            order = [line[2] for line in lines
                     if line == source or line[2:4] == ["10079", "00000000"]]
            require(order == [opcode, "10079", "10079"] * len(INPUTS), f"{label}/{name} collections")
        if not legacy:
            expected.extend(list(events(entry, client, method, il, raw, owner)) * len(INPUTS))
    active = False
    for line in trace.read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        require(len(row) == 9 and row[0].split("::")[-1] not in rejected, "unexpected event")
        if row[1] == client and row[6] in DEFS.values():
            require(active == (row[-1] == "return"), "unbalanced constructor")
            active = not active
            observed.append(row)
        elif active:
            observed.append(row)
    require(observed == expected and not active, f"{label} wrong constructor tree")
    print("PASS", label, len(actual), "rows", len(observed), "constructor events", flush=True)


def variant(out, dll, label, image, names):
    altered = out / (label + ".dll")
    altered.write_bytes(image)
    oracle = subprocess.run(["dotnet", "exec", "--runtimeconfig", dll.with_suffix(".runtimeconfig.json"),
                             "--fx-version", "10.0.14", altered], capture_output=True, timeout=120)
    (out / (label + ".reference.tsv")).write_bytes(oracle.stdout)
    (out / (label + ".sites.tsv")).write_bytes(oracle.stderr)
    oracle.check_returncode()
    rows = {}
    for line in oracle.stdout.decode("ascii").splitlines():
        _, name, *values = line.split("\t")
        if name in names:
            require(name not in rows and len(values) == len(INPUTS), "bad variant oracle")
            rows[name] = list(map(int, values))
    require(rows.keys() == set(names), "missing variant oracle")
    return altered, rows


def direct_call(hosts, out, images, dll, sites):
    """Exercise call .ctor on a local as well as newobj on the evaluation stack."""
    image = dll.read_bytes()
    changed = {}
    for name, constant in (("ArrayWrite", 47), ("ArrayRead", 51), ("ByteArray", 37), ("BlockRead", 17)):
        method, il, raw, token, owner, body = sites[name]
        index = int(il[3:], 16)
        start = 13 if name == "BlockRead" else 7
        if name == "BlockRead":
            require(index == 21 and body[12:17] == b"\x0a\x12\x00\x1b\x28", "stack element source")
        else:
            require(index == 14 and body[6:9] in (b"\x0a\x06\x17", b"\x0a\x06\x18") and
                    body[9] == 0x8f, "array element source")
        require(body[index] == 0x73 and body[index+5] == 0x0b and image.count(body) == 1,
                "direct call fixture drift")
        # Push ldloca.s 1 before the element reference. Replace newobj/stloc.1
        # with call, then shorten ldc.i4.s to ldc.i4.7 to keep all RVAs stable.
        tail = body[index+6:].replace(bytes((0x1f, constant)), b"\x1d")
        patched = (body[:start] + b"\x12\x01" + body[start:index] + b"\x28" +
                   body[index+1:index+5] + tail)
        require(len(body) == len(patched), "unexpected IL size")
        changed[name] = method, f"IL_{index+2:04X}", raw, token, owner, patched
        image = image.replace(body, patched)
    altered, rows = variant(out, dll, "direct", image, changed)
    for name, values in rows.items():
        mask = 255 if CASES[name][1] == "Byte" else -1
        require(values == [(x ^ 6) & mask for x in INPUTS], "direct call oracle")
    check(hosts, out, "direct", images, altered, rows, changed)


def frame_address(hosts, out, images, dll, sites):
    # ldarga.s 0 is a valid managed reference. This runtime slice only
    # admits external Int32 cells and must decline these frame-local inputs.
    image = dll.read_bytes()
    for name in ("ArrayWrite", "ArrayRead"):
        _, il, _, _, _, body = sites[name]
        require(il == "IL_000E" and body[9] == 0x8f and image.count(body) == 1, "frame fixture drift")
        replacement = body[:7] + b"\x0f\x00" + bytes(5) + body[14:]
        image = image.replace(body, replacement)
    altered, rows = variant(out, dll, "frame", image, ("ArrayWrite", "ArrayRead", "BoxWrite"))
    require(rows["ArrayWrite"] == [1] * len(INPUTS) and rows["ArrayRead"] == [x ^ 1 for x in INPUTS],
            "frame reference oracle")
    check(hosts, out, "cross-frame", images, altered, rows, sites, {"ArrayWrite": 5, "ArrayRead": 5})


def mixed_call(hosts, out, images, dll, sites):
    # One physical MemberRef must serve both newobj and call in the same
    # method. The second construction points the local at a different cell.
    method, il, raw, token, owner, body = sites["ByteArray"]
    image = dll.read_bytes()
    require(il == "IL_000E" and image.count(body) == 1 and body[25:29] == b"\x12\x01\x16\x28",
            "mixed constructor fixture drift")
    again = b"\x12\x01\x06\x18" + body[9:14] + b"\x28" + body[15:19]
    write = body[25:33] + b"\x02\xd2\x52\x06\x18\x91"
    patched = body[:20] + again + write + b"\x00\x00\x2a"
    require(len(body) == len(patched), "wrong mixed body size")
    altered, rows = variant(out, dll, "mixed", image.replace(body, patched), {"ByteArray"})
    require(rows["ByteArray"] == [x & 255 for x in INPUTS], "mixed constructor oracle")
    actual, dispatch, trace = invoke(hosts, out, "mixed", images, altered, rows)
    require([actual["ByteArray", x] for x in INPUTS] == [(x & 255, 0) for x in INPUTS], "mixed values")
    entry = "Entry::ByteArray"
    expected, managed = [], []
    for offset, opcode in ((il, "73"), ("IL_001D", "28")):
        expected.extend([[entry, offset, opcode, raw, entry, method],
                         [owner + "::.ctor", offset, "20000", token, entry, method]])
        managed.extend(events(entry, digest(altered), method, offset, raw, owner))
    require([row for row in dispatch if row[1] in (il, "IL_001D")] == expected * len(INPUTS), "mixed dispatch")
    observed = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    require([row for row in observed if row[6] == token] == managed * len(INPUTS), "mixed events")
    print("PASS mixed 5 rows 10 constructor calls")


def run(hosts, runtime, out, before):
    images = framework(runtime)
    out.mkdir(parents=True)
    dll, rows, sites = prepare(out)
    if before:
        check(before, out, "before", images, dll, rows, sites)
    check(hosts, out, "full", images, dll, rows, sites)
    for label, dependencies in (("no-core", images[:1]), ("no-facade", images[1:]), ("absent", [])):
        check(hosts, out, label, dependencies, dll, rows, sites, dict.fromkeys(rows, 5))
    original = dll.read_bytes()
    # Preserve method structure while switching the closed type or attempting
    # to turn a readonly element into a writable view. Keep a valid neighbor.
    for name, other, status in (("ArrayWrite", "ByteArray", 3), ("BlockRead", "ArrayRead", 3),
                                ("ReadonlyByte", "ByteArray", 5), ("ReadonlyWord", "ArrayWrite", 5)):
        _, il, _, _, _, body = sites[name]
        offset = int(il[3:], 16) + 1
        require(original.count(body) == 1, "ambiguous mutation")
        raw = int(sites[other][2], 16).to_bytes(4, "little")
        altered = out / (name + ".dll")
        altered.write_bytes(original.replace(body, body[:offset] + raw + body[offset + 4:]))
        check(hosts, out, "cross-" + name, images, altered,
              {name: rows[name], "BoxWrite": rows["BoxWrite"]}, sites, {name: status})
    # Switching only the opcode to call leaves its required receiver missing.
    for name in ("ArrayRead", "ByteArray"):
        _, il, _, _, _, body = sites[name]
        offset = int(il[3:], 16)
        require(original.count(body) == 1 and body[offset] == 0x73, "ambiguous opcode edit")
        altered = out / (name + "Call.dll")
        altered.write_bytes(original.replace(body, body[:offset] + b"\x28" + body[offset+1:]))
        check(hosts, out, "cross-call-" + name, images, altered,
              {name: rows[name], "BoxWrite": rows["BoxWrite"]}, sites, {name: 3})
    direct_call(hosts, out, images, dll, sites)
    frame_address(hosts, out, images, dll, sites)
    mixed_call(hosts, out, images, dll, sites)
    check(hosts, out, "restored", images[::-1], dll, rows, sites)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out", "before"):
        parser.add_argument("--" + flag, type=Path, required=flag != "before")
    args = parser.parse_args()
    run(args.hosts, args.runtime, args.out, args.before)
