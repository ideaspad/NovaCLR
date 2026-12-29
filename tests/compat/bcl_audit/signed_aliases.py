"""TASK-054, signed-call aliases on Windows x64, .NET 10.0.14.

python -B tests/compat/bcl_audit/signed_aliases.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import check_patterns
from float_cases import PATTERNS
from math_cases import cast, choose
from migration import require
from scalar_cases import framework
from signed_cases import SETUP, SIGNED, witness


HALF = (0, 0x8000, 0x7C00, 0xFC00, 1, 0x7E12, 0xFE34, 0x7C01, 0xFC01, 0x8001,
        0x03FF, 0x0400, 0xFBFF, 0xBC01, 0x7DFF)


def entries():
    for width in (32, 64):
        check_patterns(width, PATTERNS[width], 15)
    require(len(HALF) == len(set(HALF)) == 15, "Half pattern inventory")
    for start in range(0, 15, 5):
        for tag, width, kind, owner in (("S", 32, "int", "Single"), ("D", 64, "long", "Double")):
            bits = PATTERNS[width][start:start+5]
            signs = [b >> (width - 1) for b in bits]
            raw = choose([cast(kind, f"0x{b:X}UL") for b in bits])
            setup = f"var f = BitConverter.Int{width}BitsTo{owner}({raw}); return "
            src, generic = "Input" + tag, "Generic" + tag
            yield "Int" + tag, ["Int" + tag], f"return {kind}.IsNegative({raw}) ? 1 : 0;", signs
            yield generic, [src, generic], setup + "Sign(f) ? 1 : 0;", signs
            # One caller exercises both the constrained and ordinary IsNegative paths.
            expr = f"(Sign(f) ? 2 : 0) | ({owner}.IsNegative(f) ? 1 : 0);"
            yield "Both" + tag, [src, generic, "Negative" + tag], setup + expr, [3 * s for s in signs]
            if width == 32:
                signed = "BitConverter.SingleToInt32Bits(f)"
                yield "Extend", [src, "BitsS"], setup + f"(int)((long){signed} >> 32);", [-s for s in signs]
                yield "Zero", [src, "BitsS"], setup + f"(int)((long)(uint){signed} >> 32);", [0] * len(INPUTS)
            else:
                high = setup + "(int)(BitConverter.DoubleToInt64Bits(f) >> 63);"
                yield "Shift", [src, "BitsD"], high, [-s for s in signs]
                yield "Native", [src, "Cast", "Native"], setup + "NFloat.IsNegative((NFloat)f) ? 1 : 0;", signs
        bits = HALF[start:start+5]
        raw = choose([cast("short", f"0x{b:X}") for b in bits])
        setup = f"var h = BitConverter.Int16BitsToHalf({raw}); return "
        yield "HalfSign", ["Half", "HalfSign"], setup + "Half.IsNegative(h) ? 1 : 0;", [b >> 15 for b in bits]
        yield "HalfBits", ["Half", "HalfBits"], setup + "BitConverter.HalfToInt16Bits(h);", [
            (b ^ 0x8000) - 0x8000 for b in bits]


# Decode instruction boundaries before resolving a MemberRef, MethodSpec or constrained type.
ORACLE = r"""
    public static bool Sign<T>(T x) where T : INumberBase<T> => T.IsNegative(x);
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        var ops = typeof(OpCodes).GetFields().Where(f => f.FieldType == typeof(OpCode))
            .Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => (ushort)op.Value);
        var flags = BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly;
        foreach (var m in typeof(Entry).GetMethods(flags))
        {
            if (m.Name == "Main") continue;
            if (m.Name != "Sign")
            {
                var f = m.CreateDelegate<Converter<int, int>>();
                Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
            }
            var il = m.GetMethodBody().GetILAsByteArray();
            for (int i = 0; i < il.Length; )
            {
                int start = i;
                int code = il[i++];
                if (code == 0xFE) code = 0xFE00 | il[i++];
                var op = ops[(ushort)code];
                if (op == OpCodes.Call)
                {
                    int raw = BitConverter.ToInt32(il, i);
                    var args = m.GetGenericArguments();
                    var target = m.Module.ResolveMethod(raw, null, args);
                    var type = target.DeclaringType;
                    var module = target.IsGenericMethod ? m.Module : typeof(object).Module;
                    if (!target.IsStatic || target.Module != module)
                        throw new Exception(m.Name);
                    if (m.Name == "Sign" && (start != 7 || il[1] != 0xFE || il[2] != 0x16 ||
                        type.GetGenericArguments().Single() != args[0] ||
                        m.Module.ResolveType(BitConverter.ToInt32(il, 3), null, args) != args[0]))
                        throw new Exception("constraint");
                    if (target.Name == "SingleToInt32Bits" &&
                        il[i + 4] != (m.Name.StartsWith("Extend_") ? OpCodes.Conv_I8 : OpCodes.Conv_U8).Value)
                        throw new Exception("widening");
                    string owner = (type.IsGenericType ? type.GetGenericTypeDefinition() : type).FullName;
                    string sig = target.IsGenericMethod ? target.GetGenericArguments().Single().FullName :
                        Convert.ToHexString(m.Module.ResolveSignature(raw));
                    // TypeRef rows for Half and NFloat belong to this caller. Check resolved types
                    // instead of copying those caller-specific row numbers to another assembly.
                    var parameter = target.GetParameters().Single().ParameterType;
                    var result = ((MethodInfo)target).ReturnType;
                    if (parameter == typeof(Half) || parameter == typeof(NFloat) ||
                        result == typeof(Half) || result == typeof(NFloat))
                        sig = $"{result.FullName}({parameter.FullName})";
                    Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{start:X4}\t{raw:X8}\t" +
                        $"{target.MetadataToken:X8}\t{owner}::{target.Name}\t{sig}");
                }
                i += op.OperandType switch {
                    OperandType.InlineNone => 0,
                    OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                    OperandType.InlineI or OperandType.InlineBrTarget or
                        OperandType.InlineMethod or OperandType.InlineType => 4,
                    OperandType.InlineI8 => 8, _ => throw new Exception(op.Name)
                };
            }
        }
    }
}"""


def prepare(out):
    source = ["using System; using System.Linq; using System.Numerics; using System.Runtime.InteropServices;",
              "using System.Reflection; using System.Reflection.Emit;", "public static class Entry", "{"]
    rows, order = {}, {}
    for i, (key, calls, body, values) in enumerate(entries()):
        name = f"{key}_{i//12}"
        source.append(f"    public static int {name}(int x) {{ {body} }}")
        rows[name], order[name] = values, calls
    caller = build(out / "caller", "AliasClient", "\n".join([*source, ORACLE]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "oracle.log").write_bytes(proc.stderr)
    require(proc.returncode == 0, "reference failure")
    core, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core)) == CORE, "reference CoreLib")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    sites = defaultdict(list)
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    expected = [["Entry", n, *map(str, v)] for n, v in rows.items()]
    require(len(rows) == 36 and expected == [r.split("\t") for r in proc.stdout.decode().splitlines()], "oracle")
    return caller, rows, order, sites

# Pinned CoreLib definitions, raw or resolved MemberRef signatures, retained handler and operation.
NFLOAT = "System.Runtime.InteropServices.NFloat"
NATIVE = {
    **{key: (*SETUP[key][:3], "100A3", f"{SETUP[key][3]:08X}") for key in ("InputS", "InputD")},
    "IntS": ("060016BB", "System.Int32::IsNegative", "00010208", "100E5", "00003D08"),
    "IntD": ("0600174D", "System.Int64::IsNegative", "0001020A", "100E5", "00003D0A"),
    "Cast": ("06007D5E", NFLOAT + "::op_Explicit", f"{NFLOAT}(System.Double)", "100E5", "00007884"),
    "Native": ("06007D8F", NFLOAT + "::IsNegative", f"System.Boolean({NFLOAT})", "100E5", "00003D84"),
    "Half": ("06000D4E", "System.BitConverter::Int16BitsToHalf", "System.Half(System.Int16)", "100A3", "0000003E"),
    "HalfSign": ("06001484", "System.Half::IsNegative", "System.Boolean(System.Half)", "100E5", "00003D81"),
    "HalfBits": ("06000D4D", "System.BitConverter::HalfToInt16Bits", "System.Int16(System.Half)", "100A3", "00000036"),
}
GENERIC = {"GenericS": ("System.Single", "0C000036"), "GenericD": ("System.Double", "0D000036")}


def check_sites(order, sites):
    require(set(sites) == set(order) | {"Sign"}, "call inventory")
    helper, = sites["Sign"]
    require(helper[1] == "IL_0007" and helper[2].startswith("0A") and
            helper[3:] == ["06003287", "System.Numerics.INumberBase`1::IsNegative", "0001021300"], "constraint")
    seen = {}
    for name, calls in order.items():
        for key, (method, il, raw, *target) in zip(calls, sites[name], strict=True):
            if key in GENERIC:
                expected = (helper[0], "Entry::Sign", GENERIC[key][0])
            elif key in SIGNED:
                _, _, api, token, sig, _ = SIGNED[key]
                expected = (token, "System." + api.replace(".", "::"), sig)
            else:
                expected = NATIVE[key][:3]
            require(method.startswith("06") and raw.startswith("2B" if key in GENERIC else "0A") and
                    tuple(target) == expected and seen.setdefault(raw, key) == key, f"{name} {il} {key}")
    require(len(seen) == len(NATIVE) + len(SIGNED) + len(GENERIC), "missing or duplicated alias")


def check(mode, order, rows, sites, client, actual, dispatch, events, log):
    raw, frames, errors = [], [], []
    rejected = 0
    require(set(actual) == {(name, x) for name in order for x in INPUTS}, "result inventory")
    for name, calls in order.items():
        deny = mode == "absent" and calls[-1] in SIGNED
        expected = answers(name, rows[name], "reject" if deny else "managed")
        for x, pair in zip(INPUTS, expected, strict=True):
            require(actual[name, x] == pair, f"{mode} {name} {x}: expected {pair}, got {actual[name, x]}")
        if deny:
            method, il = sites[name][-1][:2]
            reason = "unbound external method"
            # The i32-only compiler reports conv.i8 or conv.u8 following the call.
            # Keep this first diagnostic separate from a failed MemberRef binding.
            if calls[-1] == "BitsS":
                il = f"IL_{int(il[3:], 16) + 5:04X}"
                reason = "unsupported IL opcode"
            message = f"  invoke: 0x{method} {il}: {reason} [AliasClient.dll!Entry.{name}]"
            errors.extend([message] * len(INPUTS))
            rejected += len(INPUTS)
            continue

        root = "Entry::" + name
        group = []
        for key, row in zip(calls, sites[name], strict=True):
            method, il, token, *_ = row
            if key in SIGNED:
                pairs, nested = witness(name, [key], {name: [row]}, client, None, "managed")
                group.extend(pairs[:2])
                frames.extend(nested)
                continue
            group.append([root, il, "28", token, root, method])
            if key in GENERIC:
                helper, site, raw_call, *_ = sites["Sign"][0]
                group.append(["Entry::Sign", site, "28", raw_call, root, helper])
                # The operation is recorded on constrained., six bytes before its call.
                group.append(["Entry::Sign", "IL_0001", "10119", GENERIC[key][1], root, helper])
            else:
                group.append([root, il, *NATIVE[key][3:], root, method])
        raw.extend(group * len(INPUTS))
    require([line for line in log.splitlines() if "invoke:" in line] == errors, mode + " wrong rejection")
    require(dispatch == raw, mode + " wrong call site, constrained instance or dispatch")
    require(events == frames, mode + " wrong signed frame or unexpected managed alias")
    return len(actual) - rejected, rejected, len(raw), len(frames)


def verify(hosts, runtime, out):
    images = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, order, sites = prepare(out)
    check_sites(order, sites)
    inputs = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", caller, *images,
              out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii")
    summary = ["mode\tpassed\tstatus5\tdispatch_rows\tmanaged_events"]
    for mode, loads in (("loaded", images), ("absent", [])):
        actual, dispatch, managed = invoke(hosts, out, mode, loads, caller, rows)
        events = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        log = (out / f"{mode}.priority_plain.log").read_text(encoding="utf8")
        counts = check(mode, order, rows, sites, hashes[caller], actual, dispatch, events, log)
        summary.append("\t".join(map(str, (mode, *counts))))
        print("PASS", summary[-1], flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
