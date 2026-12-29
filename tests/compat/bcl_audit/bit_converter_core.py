"""TASK-034/054. Verify System.BitConverter byte[]/Span/ReadOnlySpan/ToString execute original .NET 10.0.14 CoreLib IL.

Run with --hosts HOSTS --runtime FX --out NEW [--source BitConverterCore.cs] [--baseline HOSTS].
Verifies all 55 migrated public System.BitConverter MethodDefs (06000D12..06000D48) against fresh
.NET 10.0.14 oracle outputs on dual hosts (priority_plain + bcl_audit_host), zero legacy 100A3
fallbacks on migrated paths, balanced CoreLib IL audit trees, refusal on missing/duplicate/tampered
framework assemblies, bare-load standalone preservation, reverse load order identity, same-process
recovery, and full BitConversions.cs (BitConversionCases, 21 methods / 105 rows) compatibility.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import sys

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_AUDIT = (Path(__file__).resolve().parents[3] / "tests/compat/bcl_audit")
if str(REPO_AUDIT) not in sys.path:
    sys.path.insert(0, str(REPO_AUDIT))

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require


NAMES = (
    "BoolCharInt16",
    "Int32AndInt64",
    "Wide128",
    "FloatAndHalfBits",
    "HexToString",
    "ArrayErrorsAndDetails",
    "SpanAndHexErrors",
    "PreservedScalarInterop",
)

MIGRATED_ONLY = NAMES[:-1]

# All 55 migrated public System.BitConverter MethodDef tokens in locked .NET 10.0.14 CoreLib.
MIGRATED_BC_TOKENS = {
    "06000D12": "System.BitConverter::GetBytes",
    "06000D13": "System.BitConverter::TryWriteBytes",
    "06000D14": "System.BitConverter::GetBytes",
    "06000D15": "System.BitConverter::TryWriteBytes",
    "06000D16": "System.BitConverter::GetBytes",
    "06000D17": "System.BitConverter::TryWriteBytes",
    "06000D18": "System.BitConverter::GetBytes",
    "06000D19": "System.BitConverter::TryWriteBytes",
    "06000D1A": "System.BitConverter::GetBytes",
    "06000D1B": "System.BitConverter::TryWriteBytes",
    "06000D1C": "System.BitConverter::GetBytes",
    "06000D1D": "System.BitConverter::TryWriteBytes",
    "06000D1E": "System.BitConverter::GetBytes",
    "06000D1F": "System.BitConverter::TryWriteBytes",
    "06000D20": "System.BitConverter::GetBytes",
    "06000D21": "System.BitConverter::TryWriteBytes",
    "06000D22": "System.BitConverter::GetBytes",
    "06000D23": "System.BitConverter::TryWriteBytes",
    "06000D24": "System.BitConverter::GetBytes",
    "06000D25": "System.BitConverter::TryWriteBytes",
    "06000D26": "System.BitConverter::GetBytes",
    "06000D27": "System.BitConverter::TryWriteBytes",
    "06000D28": "System.BitConverter::GetBytes",
    "06000D29": "System.BitConverter::TryWriteBytes",
    "06000D2A": "System.BitConverter::GetBytes",
    "06000D2B": "System.BitConverter::TryWriteBytes",
    "06000D2C": "System.BitConverter::ToChar",
    "06000D2D": "System.BitConverter::ToChar",
    "06000D2E": "System.BitConverter::ToInt16",
    "06000D2F": "System.BitConverter::ToInt16",
    "06000D30": "System.BitConverter::ToInt32",
    "06000D31": "System.BitConverter::ToInt32",
    "06000D32": "System.BitConverter::ToInt64",
    "06000D33": "System.BitConverter::ToInt64",
    "06000D34": "System.BitConverter::ToInt128",
    "06000D35": "System.BitConverter::ToInt128",
    "06000D36": "System.BitConverter::ToUInt16",
    "06000D37": "System.BitConverter::ToUInt16",
    "06000D38": "System.BitConverter::ToUInt32",
    "06000D39": "System.BitConverter::ToUInt32",
    "06000D3A": "System.BitConverter::ToUInt64",
    "06000D3B": "System.BitConverter::ToUInt64",
    "06000D3C": "System.BitConverter::ToUInt128",
    "06000D3D": "System.BitConverter::ToUInt128",
    "06000D3E": "System.BitConverter::ToHalf",
    "06000D3F": "System.BitConverter::ToHalf",
    "06000D40": "System.BitConverter::ToSingle",
    "06000D41": "System.BitConverter::ToSingle",
    "06000D42": "System.BitConverter::ToDouble",
    "06000D43": "System.BitConverter::ToDouble",
    "06000D44": "System.BitConverter::ToString",
    "06000D45": "System.BitConverter::ToString",
    "06000D46": "System.BitConverter::ToString",
    "06000D47": "System.BitConverter::ToBoolean",
    "06000D48": "System.BitConverter::ToBoolean",
}

REQUIRED_NESTED_IL = {
    "06000D4A": "System.BitConverter::Int64BitsToDouble",
    "06000D4C": "System.BitConverter::Int32BitsToSingle",
    "06000D4E": "System.BitConverter::Int16BitsToHalf",
    "06001472": "System.Half::.ctor",
    "06001E7F": "System.Span`1::op_Implicit",
    "06001E74": "System.Span`1::.ctor",
    "06001E78": "System.Span`1::.ctor",
    "06001E79": "System.Span`1::get_Item",
    "06001E7A": "System.Span`1::get_Length",
    "06001CD5": "System.ReadOnlySpan`1::.ctor",
    "06001CD9": "System.ReadOnlySpan`1::get_Item",
    "06001CDA": "System.ReadOnlySpan`1::get_Length",
    "06007BAE": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
    "06007BAF": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
    "06002B43": "System.HexConverter::ToCharUpper",
    "06000966": "System.String::FastAllocateString",
    "060009BF": "System.String::GetRawStringData",
    "060009E2": "System.String::get_Length",
    "06008170": "System.Runtime.CompilerServices.TypeHandle::TypeHandleOf",
    "06000A81": "System.Type::GetTypeFromHandle",
    "06000ACC": "System.Type::get_IsValueType",
    "06000880": "System.RuntimeType::IsValueTypeImpl",
    "060008C0": "System.RuntimeType::get_TypeHandle",
    "0600084D": "System.RuntimeType::GetNativeTypeHandle",
    "06000706": "System.RuntimeTypeHandle::.ctor",
    "060006FD": "System.RuntimeTypeHandle::ToIntPtr",
    "06000705": "System.RuntimeTypeHandle::get_Value",
    "0600816B": "System.Runtime.CompilerServices.TypeHandle::.ctor",
    "0600816D": "System.Runtime.CompilerServices.TypeHandle::get_IsTypeDesc",
    "0600816E": "System.Runtime.CompilerServices.TypeHandle::AsMethodTable",
    "0600814C": "System.Runtime.CompilerServices.MethodTable::get_IsValueType",
    "060005E0": "System.GC::KeepAlive",
    "06002473": "System.ThrowHelper::ThrowArgumentNullException",
    "06002475": "System.ThrowHelper::ThrowArgumentOutOfRangeException",
    "06002476": "System.ThrowHelper::ThrowArgumentOutOfRangeException",
    "06002470": "System.ThrowHelper::ThrowArgumentException",
    "060024BD": "System.ThrowHelper::GetArgumentName",
    "060024BE": "System.ThrowHelper::GetResourceString",
    "060024B3": "System.ThrowHelper::GetArgumentOutOfRangeException",
    "060024B4": "System.ThrowHelper::GetArgumentException",
    "06000CB1": "System.ArgumentOutOfRangeException::ThrowIfNegative",
    "06000CA8": "System.ArgumentOutOfRangeException::ThrowNegative",
    "06000CB5": "System.ArgumentOutOfRangeException::ThrowIfGreaterThan",
    "060016BB": "System.Int32::IsNegative",
    "0600165A": "System.Int32::CompareTo",
    "06002151": "System.SR::get_ArgumentOutOfRange_IndexMustBeLess",
    "06001F7A": "System.SR::get_Arg_ByteArrayTooSmallForValue",
    "0600217A": "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative",
}

VIRTUAL_CALLS = {
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    (CORE, "06008170", "IL_000A", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
}


def verify_frames(frames, trace, stamp, core):
    root_tokens = Counter()
    nested_tokens = Counter()
    services = Counter()
    outcomes = Counter()
    throws = Counter()
    bc_roots = 0
    for frame in frames:
        entry, src, caller, site, operand, target, token, label = frame.row
        require(src == stamp and target == CORE, f"unexpected root images: {frame.row}")
        if token in MIGRATED_BC_TOKENS:
            require(label == MIGRATED_BC_TOKENS[token], f"unexpected root label: {frame.row}")
            root_tokens[token] += 1
            bc_roots += 1
        for event in frame.events():
            outcomes[event.event] += 1
            _, esrc, parent, loc, via, edst, child, full = event.row
            if event.event == "throw":
                require(esrc == CORE and core.method(parent).code[int(loc[3:], 16)] == 0x7A,
                        f"throw event not at 0x7A: {event.row}")
                throws[parent] += 1
            elif event.event == "enter" and event.row != frame.row:
                require(esrc == CORE and edst == CORE, f"non-CoreLib nested enter: {event.row}")
                nested_tokens[child] += 1
                if child in REQUIRED_NESTED_IL:
                    require(full == REQUIRED_NESTED_IL[child], f"nested label mismatch: {event.row}")
            elif event.event == "service":
                require(esrc == CORE and edst == CORE, f"non-CoreLib service: {event.row}")
                services[full] += 1
    missing_roots = sorted(set(MIGRATED_BC_TOKENS) - set(root_tokens))
    require(not missing_roots, f"uncovered migrated BitConverter roots ({len(missing_roots)}): {missing_roots}")
    missing_nested = sorted(set(REQUIRED_NESTED_IL) - set(nested_tokens))
    require(not missing_nested, f"uncovered nested CoreLib IL helpers: {missing_nested}")
    expected_throw_sites = {"06002473", "06002475", "06002476", "06002470", "06000CA8"}
    require(expected_throw_sites <= set(throws), f"missing throw origins: {expected_throw_sites - set(throws)}")
    # Zero legacy 100A3 (Builtin::BitConverter) dispatches across all 7 migrated-only methods!
    legacy_migrated = [r for r in trace if r[2] == "100A3" and r[4] in {f"Entry::{n}" for n in MIGRATED_ONLY}]
    require(not legacy_migrated, f"unexpected legacy 100A3 on migrated methods: {legacy_migrated[:5]}")
    # PreservedScalarInterop uses the 12 scalar bit-reinterpretation methods (each called 1-2x per input) + IsLittleEndian
    legacy_interop = [r for r in trace if r[2] == "100A3" and r[4] == "Entry::PreservedScalarInterop"]
    require(len(legacy_interop) > 0, "expected preserved scalar bit-reinterpretation 100A3 dispatches")
    print(f"PASS audit: {len(frames)} total roots ({bc_roots} BitConverter roots across all 55/55 tokens), "
          f"{len(nested_tokens)} distinct nested IL bodies, {outcomes['enter']} enters, "
          f"{outcomes['return']} returns, {outcomes['unwind']} unwinds, {outcomes['throw']} throws, "
          f"{outcomes['service']} services, 0 legacy 100A3 on migrated methods, "
          f"{len(legacy_interop)} preserved scalar 100A3 dispatches")
    return {
        "total_roots": len(frames),
        "bc_roots": bc_roots,
        "outcomes": dict(outcomes),
        "throws": dict(throws),
        "services": dict(services),
    }


def make_core_tamper(core, data):
    # Tamper BitConverter::ToBoolean(byte[], int) (06000D47) IL body while preserving PE readability.
    method = core.method("06000D47")
    start = core.offset(method.rva)
    start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)
    require(data[start:start + len(method.code)] == method.code, "unexpected ToBoolean IL")
    patched = bytearray(data)
    # Flip ldc.i4.7 (0x1D) -> ldc.i4.8 (0x1E) inside null guard
    idx = method.code.index(b"\x1d")
    patched[start + idx] = 0x1E
    yield "tampered-bc-il", ("BoolCharInt16",), bytes(patched), 5

    # Flip trailing byte to verify pinned SHA256 rejection.
    patched2 = bytearray(data)
    patched2[-1] ^= 0x01
    yield "tampered-core-sha256", ("Int32AndInt64", "HexToString"), bytes(patched2), 5


def add_main(src, names):
    entries = ", ".join(names)
    main_block = (
        "\n    public static void Main()\n"
        "    {\n"
        "        if (Environment.Version.ToString() != \"10.0.14\" || IntPtr.Size != 8) throw new Exception();\n"
        "        Console.Error.WriteLine(typeof(object).Assembly.Location);\n"
        "        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];\n"
        f"        Converter<int, int>[] methods = [{entries}];\n"
        "        foreach (var run in methods)\n"
        "            Console.WriteLine($\"Entry\\t{run.Method.Name}\\t\" + string.Join(\"\\t\", Array.ConvertAll(inputs, run)));\n"
        "    }\n}\n"
    )
    pos = src.rfind("}")
    require(pos != -1, "missing closing brace")
    return src[:pos] + main_block


def verify_bit_conversions(hosts, fx, out):
    src = (Path(__file__).resolve().parents[3] / "tests/compat/priority/BitConversions.cs").read_text(encoding="utf-8")
    src = src.replace("public static class BitConversionCases", "public static class Entry")
    bnames = (
        "ByteOrder", "HalfPatterns", "SinglePatterns", "DoublePatterns", "HexFormatting",
        "ReadErrors", "SpanErrors", "HexErrors",
        "BooleanBytes", "CharBytes", "Int16Bytes", "UInt16Bytes",
        "Int32Bytes", "UInt32Bytes", "Int64Bytes", "UInt64Bytes",
        "SingleBytes", "DoubleBytes", "HalfBytes", "Int128Bytes", "UInt128Bytes",
    )
    migrated_bnames = set(bnames) - {"HalfPatterns", "SinglePatterns", "DoublePatterns"}
    src = add_main(src, bnames)
    caller, oracle = reference(out / "bitconv21", "BitConv21Check", src, bnames)

    # 1. Forward load order with CoreLib + Runtime
    values, trace, frames = capture(hosts, fx, out / "bitconv21", caller, "forward", bnames, oracle,
                                    virtual_calls=VIRTUAL_CALLS)
    require(all(values[n, x] == (v, 0) for n in bnames for x, v in zip(INPUTS, oracle[n])),
            f"BitConversions mismatch: {[(k, v) for k, v in values.items() if v != (oracle[k[0]][INPUTS.index(k[1])], 0)][:5]}")
    legacy = [r for r in trace if r[2] == "100A3" and r[4] in {f"Entry::{n}" for n in migrated_bnames}]
    require(not legacy, f"unexpected legacy 100A3 in BitConversions migrated methods: {legacy[:5]}")

    # 2. Reverse load order byte-identical
    rev_values, rev_trace, rev_frames = capture(hosts, fx[::-1], out / "bitconv21", caller, "reverse", bnames, oracle,
                                                virtual_calls=VIRTUAL_CALLS)
    require(rev_values == values and rev_trace == trace and rev_frames == frames,
            "BitConversions reverse load order diverged")

    # 3. Bare-load standalone preservation (deps=[], no CoreLib/Runtime loaded!).
    # SinglePatterns/DoublePatterns already require CoreLib for SingleToInt32Bits/DoubleToInt64Bits
    # on NY19; all 18 migrated byte[]/Span/ToString methods + HalfPatterns (95 rows) run standalone.
    bare_names = tuple(n for n in bnames if n not in ("SinglePatterns", "DoublePatterns"))
    bare_oracle = {n: oracle[n] for n in bare_names}
    bare_values, bare_trace, bare_frames = capture(hosts, [], out / "bitconv21", caller, "bare", bare_names,
                                                   bare_oracle, virtual_calls=VIRTUAL_CALLS)
    require(all(bare_values[n, x] == (v, 0) for n in bare_names for x, v in zip(INPUTS, bare_oracle[n])),
            f"BitConversions bare-load mismatch: {[(k, v) for k, v in bare_values.items() if v != (bare_oracle[k[0]][INPUTS.index(k[1])], 0)][:5]}")
    require(not bare_frames, f"expected 0 managed frames on bare-load, got {len(bare_frames)}")
    bare_100a3 = [r for r in bare_trace if r[2] == "100A3"]
    require(len(bare_100a3) > 0, "expected bare-load standalone 100A3 path to remain active")

    print(f"PASS BitConversions.cs full 21 methods / 105 rows (forward+reverse byte-identical, "
          f"{len(frames)} managed roots, 0 migrated legacy 100A3; bare-load 19 methods / 95 rows PASS with "
          f"0 managed frames and {len(bare_100a3)} standalone 100A3)")


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "BitConverterCore", source.read_text(encoding="utf-8"), NAMES)
    stamp = digest(caller)
    print("BitConverterCore.dll", stamp)

    rec_code = """
using System;
public static class Entry
{
    public static int MigratedRead(int x) => BitConverter.ToInt32(BitConverter.GetBytes(x ^ 0x1234), 0);
    public static int MigratedHex(int x) => BitConverter.ToString(BitConverter.GetBytes(x)).Length;
    public static int Control(int x) => x ^ 0x13579;
}
"""
    rec_names = ("MigratedRead", "MigratedHex", "Control")
    rec_caller, rec_oracle = reference(out / "recovery", "BitConvRecovery", add_main(rec_code, rec_names), rec_names)

    # 1. Forward dual-host run against .NET 10.0.14 oracle.
    values, trace, frames = capture(hosts, fx, out, caller, "forward", NAMES, oracle,
                                    virtual_calls=VIRTUAL_CALLS)
    mismatches = [(n, x, values[n, x], (v, 0))
                  for n in NAMES for x, v in zip(INPUTS, oracle[n]) if values[n, x] != (v, 0)]
    require(not mismatches, f"BitConverterCore oracle mismatches: {mismatches[:8]}")
    core_path = runtime / "System.Private.CoreLib.dll"
    rt_path = runtime / "System.Runtime.dll"
    with closing(Image(core_path, CORE)) as core:
        audit_summary = verify_frames(frames, trace, stamp, core)
        core_bytes = core_path.read_bytes()
        tampers = list(make_core_tamper(core, core_bytes))

    # 2. Reverse load order: values, dispatch trace, and managed frames must be byte-identical.
    rev_values, rev_trace, rev_frames = capture(hosts, fx[::-1], out, caller, "reverse", NAMES, oracle,
                                                virtual_calls=VIRTUAL_CALLS)
    require(rev_values == values and rev_trace == trace and rev_frames == frames,
            "reverse load order changed results, trace, or managed events")
    print("PASS reverse load order: byte-identical results, dispatch trace, and managed frames")

    # 3. Pre-execution refusals + same-process recovery.
    (out / "refusals").mkdir(parents=True, exist_ok=True)
    refusals = [
        ("missing-core", [rt_path], ("MigratedRead", "MigratedHex"), 5),
        ("missing-runtime", [core_path], ("MigratedRead", "MigratedHex"), 5),
        ("duplicate-core", [core_path, rt_path, core_path], ("MigratedRead", "MigratedHex"), 5),
    ]
    for label, methods, blob, want_status in tampers:
        bad = out / f"{label}.dll"
        bad.write_bytes(blob)
        refusals.append((label, [bad, rt_path], methods, want_status))

    for label, deps, bad_methods, want_status in refusals:
        target_caller = rec_caller if bad_methods[0] in rec_names else caller
        target_oracle = rec_oracle if bad_methods[0] in rec_names else oracle
        target_all = rec_names if bad_methods[0] in rec_names else NAMES
        sub_oracle = {m: target_oracle[m] for m in bad_methods}
        rv, rt, rf = capture(hosts, deps, out / "refusals", target_caller, label, bad_methods, sub_oracle,
                             virtual_calls=VIRTUAL_CALLS)
        for m in bad_methods:
            for x in INPUTS:
                got_val, got_status = rv[m, x]
                require(got_status in (4, 5) and (want_status == got_status or label == "duplicate-core"),
                        f"refusal {label} {m}({x}): expected status {want_status}, got {(got_val, got_status)}")
        require(not rt and not rf, f"refusal {label} executed before failing: trace={len(rt)} frames={len(rf)}")
        print(f"PASS refusal {label}: pre-exec status={rv[bad_methods[0], INPUTS[0]][1]}, 0 trace, 0 frames")

    # Same-process recovery: broken call then healthy Control in one host process (missing-core).
    rv_rec, rt_rec, rf_rec = capture(hosts, [rt_path], out / "refusals", rec_caller, "same-proc-recovery",
                                     rec_names, rec_oracle, virtual_calls=VIRTUAL_CALLS)
    for m in ("MigratedRead", "MigratedHex"):
        require(all(rv_rec[m, x][1] == 5 for x in INPUTS), f"expected status 5 on {m}")
    require(all(rv_rec["Control", x] == (v, 0) for x, v in zip(INPUTS, rec_oracle["Control"])),
            "Control failed after refused BitConverter load in same process")
    require(not rf_rec, "refused BitConverter emitted managed frames during same-process recovery")
    print("PASS same-process recovery: MigratedRead/MigratedHex refused (status=5), Control 5/5 PASS")

    # 4. Full BitConversions.cs (21 methods / 105 rows): forward, reverse, AND bare-load!
    verify_bit_conversions(hosts, fx, out)

    # 5. Optional baseline comparison (repro on frozenNY19).
    if baseline is not None:
        base_out = out / "baseline"
        base_out.mkdir(parents=True, exist_ok=True)
        bv, bt, bf = capture(baseline, fx, base_out, caller, "base", NAMES, oracle,
                             virtual_calls=VIRTUAL_CALLS)
        base_mismatches = [(n, x, bv[n, x], (v, 0))
                           for n in NAMES for x, v in zip(INPUTS, oracle[n]) if bv[n, x] != (v, 0)]
        base_100a3 = sum(1 for r in bt if r[2] == "100A3" and r[4] in {f"Entry::{n}" for n in MIGRATED_ONLY})
        base_bc_roots = sum(1 for f in bf if f.row[6] in MIGRATED_BC_TOKENS)
        require(base_100a3 > 0 and base_bc_roots == 0 and len(base_mismatches) > 0,
                f"unexpected baseline: 100A3={base_100a3}, bc_roots={base_bc_roots}, mismatches={len(base_mismatches)}")
        print(f"PASS baseline delta: frozenNY19 had {base_100a3} legacy 100A3 on migrated methods, "
              f"0 CoreLib BitConverter roots, {len(base_mismatches)} oracle mismatches -> "
              f"z801 has 0 legacy 100A3, {audit_summary['bc_roots']} CoreLib roots across 55/55 tokens, 0 mismatches")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=SCRIPT_DIR / "BitConverterCore.cs")
    parser.add_argument("--baseline", type=Path, default=None)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.source, args.baseline)


if __name__ == "__main__":
    main()
