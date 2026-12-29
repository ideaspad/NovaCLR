"""Check Single NaN constants, conversions, and CoreLib classifiers on Windows x64.

Use SDK 10.0.403, --runtime pointing to Microsoft.NETCore.App/10.0.14,
--hosts containing both priority hosts and a fresh --out directory.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import LinkedEvent, LinkedFrame, parse_events

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host


PATTERNS = {
    "Positive": 0x7F812345, "Negative": 0xFF812345, "Low": 0x7F800001, "High": 0xFFBFFFFF,
    "Quiet": 0x7FC01234, "NegativeQuiet": 0xFFC12345, "Zero": 0, "NegativeZero": 0x80000000,
    "Infinity": 0x7F800000, "NegativeInfinity": 0xFF800000, "Subnormal": 1, "Finite": 0x3F800001,
}
SHADOW = """
static class LocalBitConverter
{
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    public static float Int32BitsToSingle(int bits) => BitConverter.Int32BitsToSingle(bits);
}
"""
HELPERS = """
    static int Seed = 0x7f812345;
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static int Opaque(int bits) => bits;
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static double Consume(double x) => x;
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static float Reinterpret(int bits) => BitConverter.Int32BitsToSingle(bits);
    static int PackClassifiers(float v) =>
        (Single.IsNaN(v) ? 1 : 0) |
        (Single.IsNegative(v) ? 2 : 0) |
        (Single.IsPositive(v) ? 4 : 0) |
        (Single.IsFinite(v) ? 8 : 0) |
        (Single.IsInfinity(v) ? 16 : 0) |
        (Single.IsPositiveInfinity(v) ? 32 : 0) |
        (Single.IsNegativeInfinity(v) ? 64 : 0) |
        (Single.IsNormal(v) ? 128 : 0) |
        (Single.IsSubnormal(v) ? 256 : 0) |
        (Single.IsRealNumber(v) ? 512 : 0);
"""
SELECTORS = {
    "Constant": "0x7f812345", "Opaque": "Opaque(0x7f812345)",
    "Parameter": "0x7f812345 ^ (v & 7)", "Field": "Seed",
}
CLASSIFY_INPUTS = (
    ("PosSNaNLit", "BitConverter.Int32BitsToSingle(0x7f812345)"),
    ("PosSNaNDyn", "BitConverter.Int32BitsToSingle(Opaque(0x7f812345))"),
    ("NegSNaNLit", "BitConverter.Int32BitsToSingle(unchecked((int)0xff812345u))"),
    ("NegSNaNDyn", "BitConverter.Int32BitsToSingle(Opaque(unchecked((int)0xff812345u)))"),
    ("NegSNaNUIntLit", "BitConverter.UInt32BitsToSingle(0xff812345u)"),
    ("NegSNaNUIntDyn", "BitConverter.UInt32BitsToSingle(unchecked((uint)Opaque(unchecked((int)0xff812345u))))"),
    ("SingleNaN", "Single.NaN"),
    ("NegZero", "-0.0f"),
    ("PosZero", "0.0f"),
    ("Subnormal", "BitConverter.Int32BitsToSingle(1)"),
    ("PosInf", "Single.PositiveInfinity"),
    ("NegInf", "Single.NegativeInfinity"),
)
SINGLE_OPS = (
    ("AbsSingle", "Single.Abs({neg})", "System.Single::Abs"),
    ("AbsMathF", "MathF.Abs({neg})", "System.MathF::Abs"),
    ("CopySignSingle", "Single.CopySign({pos}, -1.0f)", "System.Single::CopySign"),
    ("CopySignMathF", "MathF.CopySign({pos}, -1.0f)", "System.MathF::CopySign"),
    ("MinSingle", "Single.Min({pos}, 1.0f)", "System.Single::Min"),
    ("MaxSingle", "Single.Max({pos}, 1.0f)", "System.Single::Max"),
    ("BitInc", "Single.BitIncrement({pos})", "System.Single::BitIncrement"),
    ("BitDec", "Single.BitDecrement({pos})", "System.Single::BitDecrement"),
)


def source():
    methods = {}
    helpers = HELPERS

    def single(name, expression, setup=""):
        methods[name] = (f"    public static int {name}(int x) {{ {setup} "
                         f"return BitConverter.SingleToInt32Bits({expression}); }}")

    for label, bits in PATTERNS.items():
        for mode, arg in (("Literal", "raw"), ("Dynamic", "Opaque(raw)")):
            raw = arg.replace("raw", f"unchecked((int)0x{bits:08x}u)")
            single(label + mode, f"BitConverter.Int32BitsToSingle({raw})")
            single(label + mode + "Unsigned", f"BitConverter.UInt32BitsToSingle(unchecked((uint){raw}))")

    for suffix, arg in SELECTORS.items():
        helpers += f"    static float Pick{suffix}(int v) => BitConverter.Int32BitsToSingle({arg});\n"
        single("Direct" + suffix, f"Pick{suffix}(x)")
        delegate = f"new Func<int, float>(Pick{suffix})"
        single("Delegate" + suffix, delegate + "(x)")
        for op in ("Min", "Max"):
            single(op + suffix, f"Enumerable.{op}<int>(items, {delegate})", "int[] items = [x];")

    for suffix, bits in (("Literal", "0x7f812345"), ("Runtime", "Opaque(0x7f812345)"),
                         ("Signed", "Opaque(unchecked((int)0xff812345u))")):
        a = f"BitConverter.Int32BitsToSingle({bits})"
        single("Negate" + suffix, f"-{a}")
        single("Identity" + suffix, f"(float)(double){a}")
        single("Widen" + suffix, f"(float)Consume((double){a})")
        for name, op, rhs in (("Add", "+", "1.0f"), ("Subtract", "-", "1.0f"),
                              ("Multiply", "*", "2.0f"), ("Divide", "/", "2.0f"), ("Rem", "%", "1.0f")):
            single(name + suffix, f"{a} {op} {rhs}")
            single(name + suffix + "Reversed", f"{rhs} {op} {a}")

    single("ChainIdentity", "(float)(double)(float)(double)BitConverter.Int32BitsToSingle(Opaque(0x7f812345))")
    single("BranchWiden", "(float)(x > 0 ? (double)BitConverter.Int32BitsToSingle(Opaque(0x7f812345)) : 1.0)")

    # The first call consumes a merged stack operand. In the second case
    # each branch contains its own bit conversion before the values join.
    single("Merge", "BitConverter.Int32BitsToSingle(x > 0 ? Opaque(0x7f812345) : 0x7f812345)")
    single("Separate", "x > 0 ? BitConverter.Int32BitsToSingle(Opaque(0x7f812345))"
           " : BitConverter.Int32BitsToSingle(0x7f812345)")
    methods["SwitchMerge"] = (
        "    public static int SwitchMerge(int x) { "
        "int b = x switch { 0 => Opaque(0x7f812345), 1 => 0x7f812345, _ => 0x7f812345 }; "
        "return BitConverter.SingleToInt32Bits(BitConverter.Int32BitsToSingle(b)); }"
    )
    methods["TryCatchLit"] = (
        "    public static int TryCatchLit(int x) { "
        "try { if (x == 0) throw new InvalidOperationException(); "
        "return BitConverter.SingleToInt32Bits(BitConverter.Int32BitsToSingle(0x7f812345)); } "
        "catch (InvalidOperationException) { "
        "return BitConverter.SingleToInt32Bits(BitConverter.Int32BitsToSingle(unchecked((int)0xff812345u))); } }"
    )
    methods["FilterLit"] = (
        "    public static int FilterLit(int x) { int seen = 0; "
        "try { throw new InvalidOperationException(); } "
        "catch (InvalidOperationException) when "
        "((seen = BitConverter.SingleToInt32Bits(BitConverter.Int32BitsToSingle(0x7f812345))) != 0) "
        "{ return seen; } }"
    )
    single("ThroughMethod", "Reinterpret(0x7f812345)")
    single("ShadowBitConverter", "LocalBitConverter.Int32BitsToSingle(0x7f812345)")
    single("ThroughBytes", "BitConverter.ToSingle(BitConverter.GetBytes(0x7f812345), 0)")
    single("ExactSingle", "(float)(double)BitConverter.Int32BitsToSingle(Opaque(0x7f866911))")
    for i in range(2):
        single("Raw" + str(i), f"{13713.125 + i}f")
    for shift in (0, 32):
        name = "Double" + str(shift)
        methods[name] = (f"    public static int {name}(int x) => (int)(BitConverter.DoubleToInt64Bits("
                         f"BitConverter.Int64BitsToDouble(0x7ff123456789abcdL)) >> {shift});")
        raw_name = "DoubleRaw" + str(shift)
        methods[raw_name] = (f"    public static int {raw_name}(int x) => (int)(BitConverter.DoubleToInt64Bits("
                             f"13713.125) >> {shift});")
    single("RoundSingle", "(Opaque(16777216) + 1.0f) - 16777216.0f")
    single("RoundDouble", "(float)((Opaque(16777216) + 1.0) - 16777216.0)")
    single("NarrowTies", "(float)(1.0 + (2 * (x & 3) + 1) / 16777216.0)")
    single("Tiny", "BitConverter.Int32BitsToSingle(Opaque(2)) / 2.0f")
    single("Underflow", "BitConverter.Int32BitsToSingle(Opaque(1)) / 2.0f")
    single("Overflow", "BitConverter.Int32BitsToSingle(Opaque(0x7f7fffff)) * 2.0f")
    single("NegativeZeroResult", "BitConverter.Int32BitsToSingle(Opaque(int.MinValue)) / 2.0f")

    for label, expr in CLASSIFY_INPUTS:
        methods["Classify" + label] = f"    public static int Classify{label}(int x) => PackClassifiers({expr});"

    for suffix, pos, neg in (
        ("Lit", "BitConverter.Int32BitsToSingle(0x7f812345)",
         "BitConverter.Int32BitsToSingle(unchecked((int)0xff812345u))"),
        ("Dyn", "BitConverter.Int32BitsToSingle(Opaque(0x7f812345))",
         "BitConverter.Int32BitsToSingle(Opaque(unchecked((int)0xff812345u)))"),
    ):
        for name, template, _ in SINGLE_OPS:
            single(name + suffix, template.format(pos=pos, neg=neg))

    code, names = caller(methods)
    code = code.replace("public static class SumCases", SHADOW + "\npublic static class SumCases")
    return code.replace("    public static int Accelerated", helpers + "    public static int Accelerated"), names


def patch_literals(dll):
    # C# has no syntax for a signaling ldc.r4/ldc.r8, and usually elides conv.r4
    # on Single. Keep opcode widths and all call tokens unchanged.
    binary = dll.read_bytes()
    for i, bits in enumerate((0x7F812345, 0xFF812346)):
        original = b"\x22" + struct.pack("<f", 13713.125 + i) + b"\x28"
        require(binary.count(original) == 1, "unexpected ldc.r4 site")
        binary = binary.replace(original, b"\x22" + struct.pack("<I", bits) + b"\x28")
    orig_r8 = b"\x23" + struct.pack("<d", 13713.125)
    require(binary.count(orig_r8) == 2, "unexpected ldc.r8 sites")
    binary = binary.replace(orig_r8, b"\x23" + struct.pack("<Q", 0x7FF123456789ABCD))
    start = b"\x20" + struct.pack("<I", 0x7F866911) + b"\x28"
    require(binary.count(start) == 1, "unexpected conversion site")
    site = binary.index(start)
    require(binary[site + 10] == 0x28 and binary[site + 15:site + 18] == b"\x6c\x6b\x28", "identity IL")
    dll.write_bytes(binary[:site + 15] + b"\x6b" + binary[site + 16:])


def prepare(out, runtime):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SingleConstants", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    patch_literals(dll)
    data = oracle(out, "default", dll, names, runtime / "System.Linq.dll")
    tier0 = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                           env=dict(os.environ, DOTNET_TieredCompilation="0"),
                           capture_output=True, text=True, check=True, cwd=out, timeout=180)
    tier0_data = {r[1]: list(map(int, r[2:])) for r in (line.split("\t") for line in tier0.stdout.splitlines())}
    for name, values in data.items():
        if name not in PROBES and name not in ("RemLiteral", "RemLiteralReversed"):
            require(tier0_data[name] == values, "Tier0/Tier1 reference mismatch on " + name)

    # Require an observable signal/quiet distinction in the independent
    # reference. Do not derive the differential answers from these checks.
    for name, bits in (("Raw0", 0x7FC12345), ("Raw1", 0xFFC12346), ("PositiveLiteral", 0x7FC12345),
                       ("PositiveDynamic", 0x7F812345), ("Merge", 0x7F812345), ("SwitchMerge", 0x7F812345),
                       ("ExactSingle", 0x7F866911), ("ChainIdentity", 0x7F812345),
                       ("ThroughBytes", 0x7F812345), ("ThroughMethod", 0x7F812345),
                       ("ShadowBitConverter", 0x7F812345), ("FilterLit", 0x7FC12345),
                       ("IdentityRuntime", 0x7F812345), ("WidenRuntime", 0x7FC12345),
                       ("AbsSingleLit", 0x7FC12345), ("AbsSingleDyn", 0x7F812345),
                       ("CopySignSingleLit", 0xFFC12345), ("CopySignSingleDyn", 0xFF812345),
                       ("MinSingleLit", 0x7FC12345), ("MinSingleDyn", 0x7F812345),
                       ("BitIncLit", 0x7FC12345), ("BitIncDyn", 0x7F812345),
                       ("ClassifyPosSNaNLit", 0x5), ("ClassifyPosSNaNDyn", 0x5),
                       ("ClassifyNegSNaNLit", 0x3), ("ClassifyNegSNaNDyn", 0x3),
                       ("ClassifyNegZero", 0x20A), ("ClassifyPosZero", 0x20C),
                       ("ClassifySubnormal", 0x30C), ("ClassifyPosInf", 0x234), ("ClassifyNegInf", 0x252),
                       ("RoundSingle", 0), ("RoundDouble", 0x3F800000),
                       ("Double32", 0x7FF12345), ("DoubleRaw32", 0x7FF12345)):
        require(all((v & 0xffffffff) == bits for v in data[name]), "unexpected reference " + name)
    require(len(set(data["Separate"])) == 2, "branch identity")
    require(len(set(data["BranchWiden"])) == 2 and (data["BranchWiden"][1] & 0xffffffff) == 0x7FC12345,
            "widening merge identity")
    require((data["TryCatchLit"][0] & 0xffffffff) == 0xFFC12345 and
            (data["TryCatchLit"][1] & 0xffffffff) == 0x7FC12345, "try/catch literal identity")
    return dll, {k: v for k, v in data.items() if k not in PROBES}


BITCASTS = {
    "System.BitConverter::SingleToInt32Bits": ("06000D4B", "2B000237"),
    "System.BitConverter::UInt32BitsToSingle": ("06000D52", "2B00023C"),
    "System.BitConverter::DoubleToInt64Bits": ("06000D49", "2B000235"),
}
CLASSIFIERS = {
    "System.Single::IsNaN": "06001D95",
    "System.Single::IsNegative": "06001D97",
    "System.Single::IsPositive": "06001E26",
    "System.Single::IsFinite": "06001D93",
    "System.Single::IsInfinity": "06001D94",
    "System.Single::IsPositiveInfinity": "06001D9A",
    "System.Single::IsNegativeInfinity": "06001D98",
    "System.Single::IsNormal": "06001D99",
    "System.Single::IsSubnormal": "06001D9B",
    "System.Single::IsRealNumber": "06001E27",
}
CORE_OPS = {
    "System.Single::Abs": "06001E1C",
    "System.MathF::Abs": "060006B6",
    "System.Single::CopySign": "06001E11",
    "System.MathF::CopySign": "060006B9",
    "System.Single::Min": "06001E15",
    "System.Single::Max": "06001E12",
    "System.Single::BitIncrement": "06001DF5",
    "System.Single::BitDecrement": "06001DF4",
}
LINQ_OPS = {
    "System.Linq.Enumerable::Min": "060000D1",
    "System.Linq.Enumerable::Max": "060000B0",
}


def validate(data, dispatch, managed, dll):
    roots = list(parse_events(managed))
    require(not any(r[2] == "1002F" for r in dispatch), "native selector terminal")
    require(not any(r[2] == "100E5" for r in dispatch), "native classifier or math fallback")
    counts = Counter()
    for frame in roots:
        require(isinstance(frame, LinkedFrame) and frame.outcome == "return", "unmatched call")
        target = frame.row[7]
        entry = frame.row[0]
        if target in BITCASTS:
            token, spec = BITCASTS[target]
            require(frame.row[1] == dll and frame.row[5:] == (CORE, token, target),
                    "unexpected BitConverter identity")
            child = LinkedEvent((entry, CORE, token, "IL_0001", spec, CORE, "06008369",
                                 "System.Runtime.CompilerServices.Unsafe::BitCast"), "service")
            require(frame.children == (child,), "bitcast service mismatch")
        elif target in CLASSIFIERS:
            require(frame.row[1] == dll and frame.row[5:] == (CORE, CLASSIFIERS[target], target),
                    "unexpected classifier identity")
        elif target in CORE_OPS:
            require(frame.row[1] == dll and frame.row[5:] == (CORE, CORE_OPS[target], target),
                    "unexpected Single/MathF identity")
        elif target in LINQ_OPS:
            require(frame.row[1] == dll and frame.row[5:] == (LINQ, LINQ_OPS[target], target),
                    "unexpected selector identity")
        else:
            raise ValueError("unexpected root " + target)
        counts[entry, target] += 1
    expected = Counter()
    op_targets = {prefix: target for prefix, _, target in SINGLE_OPS}
    for name in data:
        entry = "SumCases::" + name
        if name.startswith("Classify"):
            for target in CLASSIFIERS:
                expected[entry, target] = len(INPUTS)
            if "UInt" in name:
                expected[entry, "System.BitConverter::UInt32BitsToSingle"] = len(INPUTS)
            continue
        expected[entry, "System.BitConverter::DoubleToInt64Bits" if name.startswith("Double")
                 else "System.BitConverter::SingleToInt32Bits"] = len(INPUTS)
        if name.endswith("Unsigned"):
            expected[entry, "System.BitConverter::UInt32BitsToSingle"] = len(INPUTS)
        if name.startswith(("MinConstant", "MinOpaque", "MinParameter", "MinField")):
            expected[entry, "System.Linq.Enumerable::Min"] = len(INPUTS)
        elif name.startswith(("MaxConstant", "MaxOpaque", "MaxParameter", "MaxField")):
            expected[entry, "System.Linq.Enumerable::Max"] = len(INPUTS)
        else:
            for prefix, target in op_targets.items():
                if name.startswith(prefix):
                    expected[entry, target] = len(INPUTS)
                    break
    require(counts == expected, "missing or extra CoreLib/LINQ calls")
    return dict(Counter(f.row[7] for f in roots))


def negative_controls(data, dispatch, managed, dll):
    def must_reject(label, d, m):
        try:
            validate(data, d, m, dll)
        except ValueError:
            return
        raise AssertionError("negative control accepted: " + label)

    must_reject("native-linq-1002F", [*dispatch, ("SumCases::MinConstant", "IL_0000", "1002F", "0", "", "")], managed)
    must_reject("native-math-100E5", [*dispatch, ("SumCases::ClassifyPosSNaNLit", "IL_0000", "100E5", "0", "", "")], managed)
    no_service = [row for row in managed if not (row[8] == "service" and row[0] == "SumCases::PositiveLiteral")]
    require(len(no_service) < len(managed), "missing service fixture row")
    must_reject("dropped-bitcast-service", dispatch, no_service)
    no_classifier = [row for row in managed if not (row[0] == "SumCases::ClassifyPosSNaNLit" and row[7] == "System.Single::IsNaN")]
    require(len(no_classifier) < len(managed), "missing classifier fixture row")
    must_reject("dropped-classifier-frame", dispatch, no_classifier)
    return 4


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    runtime, hosts, out = args.runtime.resolve(), args.hosts.resolve(), args.out.resolve()
    images = dependencies(runtime)
    dll, data = prepare(out, runtime)
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {str(path): digest(path) for path in files}

    # 1. Positive dual-host run (normal and reversed dependency load order).
    result, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    dispatch, managed = map(read_rows, traces)
    totals = validate(data, dispatch, managed, digest(dll))
    controls = negative_controls(data, dispatch, managed, digest(dll))

    rev_result, rev_traces = hosts_run(out / "reversed", hosts, dll, list(reversed(images)), data)
    verify_host(rev_result, data)
    rev_totals = validate(data, *map(read_rows, rev_traces), digest(dll))
    require(rev_totals == totals, "reversed load order changed managed totals")

    # 2. Refusal without System.Private.CoreLib.dll (both typed-advancing and scalar-first-error sites).
    no_core = [image for image in images if image.name != "System.Private.CoreLib.dll"]
    typed_subset = {k: data[k] for k in ("Raw0", "PositiveLiteral", "IdentityRuntime",
                                         "ClassifyPosSNaNLit", "AbsSingleLit", "MinConstant")}
    result, traces = hosts_run(out / "missing-core-typed", hosts, dll, no_core, typed_subset)
    verify_host(result, typed_subset, typed_subset, 5, "assembly: missing identity")
    require(all(not read_rows(path) for path in traces), "executed typed subset without CoreLib")

    scalar_subset = {k: data[k] for k in ("PositiveLiteralUnsigned", "NegativeLiteralUnsigned",
                                          "ClassifyNegSNaNUIntLit")}
    result, traces = hosts_run(out / "missing-core-scalar", hosts, dll, no_core, scalar_subset)
    verify_host(result, scalar_subset, scalar_subset, 5, "unresolved linked MemberRef")
    require(all(not read_rows(path) for path in traces), "executed unsigned subset without CoreLib")

    # 3. Refusal without System.Runtime.dll (missing forwarding facade).
    no_runtime = [image for image in images if image.name != "System.Runtime.dll"]
    runtime_subset = {k: data[k] for k in ("Raw0", "PositiveLiteral", "ClassifyPosSNaNLit", "AbsSingleLit")}
    result, traces = hosts_run(out / "missing-runtime", hosts, dll, no_runtime, runtime_subset)
    verify_host(result, runtime_subset, runtime_subset, 5, "unbound external method")
    require(all(not read_rows(path) for path in traces), "executed without System.Runtime")

    # 4. Recovery with full dependencies restored after refusals.
    rec_result, rec_traces = hosts_run(out / "recovery", hosts, dll, images, data)
    verify_host(rec_result, data)
    rec_totals = validate(data, *map(read_rows, rec_traces), digest(dll))
    require(rec_totals == totals, "recovery changed managed totals")

    require(hashes == {str(path): digest(path) for path in files}, "changed host or fixture")
    rows = len(INPUTS) * len(data)
    summary = {
        "methods": len(data),
        "rows": rows,
        "loaded": totals,
        "refusals": {
            "missing_core_typed": len(typed_subset) * len(INPUTS),
            "missing_core_scalar": len(scalar_subset) * len(INPUTS),
            "missing_runtime": len(runtime_subset) * len(INPUTS),
        },
        "negative_controls": controls,
        "sha256": hashes,
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("PASS", rows, "Single constant, conversion, and classifier rows", totals)


if __name__ == "__main__":
    main()
