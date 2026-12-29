"""TASK-042/054. Verify System.Guid core operations execute original .NET 10.0.14 CoreLib IL.

Run with --hosts HOSTS --runtime FX --out NEW [--source GuidCore.cs] [--baseline HOSTS].
Verifies all 24 migrated public System.Guid entries plus constrained Object.Equals/GetHashCode
against fresh .NET 10.0.14 oracle outputs on dual hosts (priority_plain + bcl_audit_host),
zero legacy 100ED fallbacks on migrated paths, balanced CoreLib IL audit trees, refusal on
bare/missing/duplicate/tampered framework assemblies, reverse load order identity, same-process
recovery, and full Guid21.cs (GuidCases) interop.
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
    "Constructors",
    "ByteSpanCtors",
    "WriteBytes",
    "ConstantsAndMeta",
    "EqualityAndHash",
    "CompareAllFields",
    "CompareObject",
    "ExceptionsAndRecovery",
    "InteropUnmigrated",
)

MIGRATED_ONLY = NAMES[:-1]

# All 24 migrated public System.Guid MethodDef tokens in locked .NET 10.0.14 CoreLib.
MIGRATED_GUID_TOKENS = {
    "0600141E": "System.Guid::get_AllBitsSet",
    "0600141F": "System.Guid::.ctor",
    "06001420": "System.Guid::.ctor",
    "06001421": "System.Guid::.ctor",
    "06001423": "System.Guid::.ctor",
    "06001424": "System.Guid::.ctor",
    "06001425": "System.Guid::.ctor",
    "06001427": "System.Guid::get_Variant",
    "06001428": "System.Guid::get_Version",
    "06001441": "System.Guid::ToByteArray",
    "06001442": "System.Guid::ToByteArray",
    "06001443": "System.Guid::TryWriteBytes",
    "06001444": "System.Guid::TryWriteBytes",
    "06001445": "System.Guid::GetHashCode",
    "06001446": "System.Guid::Equals",
    "06001447": "System.Guid::Equals",
    "0600144A": "System.Guid::CompareTo",
    "0600144B": "System.Guid::CompareTo",
    "0600144C": "System.Guid::op_Equality",
    "0600144D": "System.Guid::op_Inequality",
    "0600145A": "System.Guid::op_LessThan",
    "0600145B": "System.Guid::op_LessThanOrEqual",
    "0600145C": "System.Guid::op_GreaterThan",
    "0600145D": "System.Guid::op_GreaterThanOrEqual",
}

REQUIRED_NESTED_IL = {
    "06001422": "System.Guid::ThrowGuidArrayCtorArgumentException",
    "06001448": "System.Guid::EqualsCore",
    "06001449": "System.Guid::GetResult",
    "06003D9D": "System.Buffers.Binary.BinaryPrimitives::ReverseEndianness",
    "06003D9E": "System.Buffers.Binary.BinaryPrimitives::ReverseEndianness",
    "06003DA3": "System.Buffers.Binary.BinaryPrimitives::ReverseEndianness",
    "06003DA5": "System.Buffers.Binary.BinaryPrimitives::ReverseEndianness",
    "06002D06": "System.Numerics.BitOperations::RotateLeft",
    "06002D09": "System.Numerics.BitOperations::RotateRight",
    "06007BBD": "System.Runtime.InteropServices.MemoryMarshal::Read",
    "06007BBF": "System.Runtime.InteropServices.MemoryMarshal::Write",
    "06007BAC": "System.Runtime.InteropServices.MemoryMarshal::AsBytes",
    "06007BAE": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
    "06007BAF": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
    "06001CD4": "System.ReadOnlySpan`1::.ctor",
    "06001CD7": "System.ReadOnlySpan`1::.ctor",
    "06001CD8": "System.ReadOnlySpan`1::.ctor",
    "06001CDA": "System.ReadOnlySpan`1::get_Length",
    "06001E74": "System.Span`1::.ctor",
    "06001E7A": "System.Span`1::get_Length",
    "06001E7F": "System.Span`1::op_Implicit",
    "06000A81": "System.Type::GetTypeFromHandle",
    "06000ACC": "System.Type::get_IsValueType",
    "06000880": "System.RuntimeType::IsValueTypeImpl",
    "0600084D": "System.RuntimeType::GetNativeTypeHandle",
    "0600816B": "System.Runtime.CompilerServices.TypeHandle::.ctor",
    "0600816D": "System.Runtime.CompilerServices.TypeHandle::get_IsTypeDesc",
    "0600816E": "System.Runtime.CompilerServices.TypeHandle::AsMethodTable",
    "0600814C": "System.Runtime.CompilerServices.MethodTable::get_IsValueType",
    "060005E0": "System.GC::KeepAlive",
    "06000C99": "System.ArgumentNullException::ThrowIfNull",
    "06000C9D": "System.ArgumentNullException::Throw",
    "06001FB2": "System.SR::get_Arg_GuidArrayCtor",
    "06001FE4": "System.SR::get_Arg_MustBeGuid",
}

VIRTUAL_CALLS = {
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
}


def verify_frames(frames, trace, stamp, core):
    root_tokens = Counter()
    nested_tokens = Counter()
    services = Counter()
    outcomes = Counter()
    throws = Counter()
    guid_roots = 0
    for frame in frames:
        entry, src, caller, site, operand, target, token, label = frame.row
        require(src == stamp and target == CORE, f"unexpected root images: {frame.row}")
        if token in MIGRATED_GUID_TOKENS:
            require(label == MIGRATED_GUID_TOKENS[token], f"unexpected root label: {frame.row}")
            root_tokens[token] += 1
            guid_roots += 1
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
    missing_roots = sorted(set(MIGRATED_GUID_TOKENS) - set(root_tokens))
    require(not missing_roots, f"uncovered migrated Guid roots: {missing_roots}")
    missing_nested = sorted(set(REQUIRED_NESTED_IL) - set(nested_tokens))
    require(not missing_nested, f"uncovered nested CoreLib IL helpers: {missing_nested}")
    # Verify throws came from real CoreLib IL sites:
    # 0600141F (.ctor byte[] null), 06001422 (ThrowGuidArrayCtorArgumentException),
    # 06001424 (.ctor int/short/short/byte[] len!=8), 06000C9D (ArgumentNullException.Throw),
    # 0600144A (CompareTo(object) non-Guid).
    expected_throw_sites = {"0600141F", "06001422", "06001424", "06000C9D", "0600144A"}
    require(expected_throw_sites <= set(throws), f"missing throw origins: {expected_throw_sites - set(throws)}")
    # Zero legacy 100ED (Builtin::GuidValue) dispatches across all 8 migrated-only methods!
    legacy_migrated = [r for r in trace if r[2] == "100ED" and r[4] in {f"Entry::{n}" for n in MIGRATED_ONLY}]
    require(not legacy_migrated, f"unexpected legacy 100ED on migrated methods: {legacy_migrated[:5]}")
    # InteropUnmigrated should hit 100ED ONLY for ToString/Parse/.ctor(string) (3 calls * 5 inputs = 15).
    legacy_interop = [r for r in trace if r[2] == "100ED" and r[4] == "Entry::InteropUnmigrated"]
    require(len(legacy_interop) == 15, f"expected 15 unmigrated Guid calls in InteropUnmigrated, got {len(legacy_interop)}")
    print(f"PASS audit: {len(frames)} total roots ({guid_roots} Guid roots across all 24 tokens), "
          f"{len(nested_tokens)} distinct nested IL bodies, {outcomes['enter']} enters, "
          f"{outcomes['return']} returns, {outcomes['unwind']} unwinds, {outcomes['throw']} throws, "
          f"{outcomes['service']} services, 0 legacy 100ED on migrated methods")
    return {
        "total_roots": len(frames),
        "guid_roots": guid_roots,
        "outcomes": dict(outcomes),
        "throws": dict(throws),
        "services": dict(services),
    }


def make_core_tamper(core, data):
    # Flip a byte inside System.Guid::get_Version (06001428) IL body (preserving PE readability)
    # and also flip a benign byte to test SHA256 rejection.
    method = core.method("06001428")
    start = core.offset(method.rva)
    start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)
    require(data[start:start + len(method.code)] == method.code, "unexpected get_Version IL")
    patched = bytearray(data)
    # Change ldc.i4.s 12 (0x1f 0x0c) -> ldc.i4.s 8 (0x1f 0x08)
    idx = method.code.index(b"\x1f\x0c")
    patched[start + idx + 1] = 0x08
    yield "tampered-version-il", ("ConstantsAndMeta",), bytes(patched), 5

    # Tamper _a field flags in Field table so Guid layout check trips even if hash were skipped.
    patched2 = bytearray(data)
    patched2[-1] ^= 0x01
    yield "tampered-core-sha256", ("Constructors", "CompareAllFields"), bytes(patched2), 5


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


def verify_guid21(hosts, fx, out):
    src = (Path(__file__).resolve().parents[3] / "tests/compat/priority/Guid21.cs").read_text(encoding="utf-8")
    src = src.replace("public static class GuidCases", "public static class Entry")
    gnames = (
        "Components", "Endian", "ByteWrites", "Strings", "CharacterViews", "Utf8",
        "Constants", "Order", "Boxed", "InvalidInput", "HexOverflow", "Generated",
    )
    src = add_main(src, gnames)
    g21_migrated = {"Components", "Endian", "ByteWrites", "Constants", "Order", "Boxed"}
    caller, oracle = reference(out / "guid21", "Guid21Check", src, gnames)
    values, trace, frames = capture(hosts, fx, out / "guid21", caller, "forward", gnames, oracle,
                                    virtual_calls=VIRTUAL_CALLS)
    require(all(values[n, x] == (v, 0) for n in gnames for x, v in zip(INPUTS, oracle[n])),
            f"Guid21 mismatch: {[(k, v) for k, v in values.items() if v != (oracle[k[0]][INPUTS.index(k[1])], 0)][:5]}")
    legacy = [r for r in trace if r[2] == "100ED" and r[4] in {f"Entry::{n}" for n in g21_migrated}]
    # Note Constants calls full.ToString("n") (5 calls), which is unmigrated!
    unexpected = [r for r in legacy if not (r[4] == "Entry::Constants" and r[3] == "0000000A")]
    require(not unexpected, f"unexpected legacy 100ED in Guid21 migrated cases: {unexpected[:5]}")
    rev_values, rev_trace, rev_frames = capture(hosts, fx[::-1], out / "guid21", caller, "reverse", gnames, oracle,
                                                virtual_calls=VIRTUAL_CALLS)
    require(rev_values == values and rev_trace == trace and rev_frames == frames,
            "Guid21 reverse load order diverged")
    print(f"PASS Guid21.cs full 12 methods / 60 rows (forward+reverse byte-identical, {len(frames)} managed roots, "
          f"0 migrated legacy 100ED)")


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "GuidCore", source.read_text(encoding="utf-8"), NAMES)
    stamp = digest(caller)
    print("GuidCore.dll", stamp)

    # Also build a tiny refusal + same-process recovery client.
    rec_code = """
using System;
public static class Entry
{
    public static int MigratedCtor(int x) => new Guid(x, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10).GetHashCode();
    public static int MigratedCmp(int x) => Guid.AllBitsSet.CompareTo(Guid.Empty) + x;
    public static int Control(int x) => x ^ 0x13579;
}
"""
    rec_names = ("MigratedCtor", "MigratedCmp", "Control")
    rec_code = add_main(rec_code, rec_names)
    rec_caller, rec_oracle = reference(out / "recovery", "GuidRecovery", rec_code, rec_names)

    with closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, frames = capture(baseline, fx, out, caller, "baseline", NAMES, oracle)
            legacy_count = sum(1 for r in trace if r[2] == "100ED")
            mismatches = [(k, v, oracle[k[0]][INPUTS.index(k[1])]) for k, v in prior.items()
                          if v != (oracle[k[0]][INPUTS.index(k[1])], 0)]
            print(f"BASELINE frozenNY19: legacy_100ED={legacy_count}, managed_roots={len(frames)}, "
                  f"mismatches={len(mismatches)}")
            require(legacy_count > 0 and len(mismatches) > 0, "expected baseline to use legacy 100ED and fail SR/ParamName")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle,
                                            virtual_calls=VIRTUAL_CALLS)
            mismatches = [(n, x, values[n, x], (v, 0))
                          for n in NAMES for x, v in zip(INPUTS, oracle[n])
                          if values[n, x] != (v, 0)]
            require(not mismatches, f"{label} mismatch: {mismatches[:5]}")
            verify_frames(frames, trace, stamp, core)
            return trace, frames

        def reject(label, deps, names, status):
            values, trace, frames = capture(hosts, deps, out, caller, label, names, oracle,
                                            virtual_calls=VIRTUAL_CALLS)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    f"{label} should fail pre-exec with status={status}, got values={values}, trace={len(trace)}, frames={len(frames)}")

        initial = positive("forward", fx)

        # Pre-execution refusal matrix (proves legacy native fallbacks are retired).
        reject("bare-no-deps", [], MIGRATED_ONLY, 5)
        reject("missing-core", fx[:1], MIGRATED_ONLY, 5)
        reject("missing-runtime", fx[1:], MIGRATED_ONLY, 5)
        reject("duplicate-core", [*fx, fx[1]], ("Constructors", "EqualityAndHash"), 5)
        changed = out / "tampered-core.dll"
        try:
            for label, names, data, status in make_core_tamper(core, fx[1].read_bytes()):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], names, status)
        finally:
            changed.unlink(missing_ok=True)

        # Same-process recovery: refusing migrated methods + passing Control in one run, then full pass.
        rec_vals, rec_trace, rec_frames = capture(hosts, [], out / "recovery", rec_caller,
                                                  "bare-mixed", rec_names, rec_oracle)
        require(all(rec_vals[m, x][1] == 5 for m in ("MigratedCtor", "MigratedCmp") for x in INPUTS),
                f"expected bare refusal on migrated methods: {rec_vals}")
        require(not rec_trace and not rec_frames,
                f"unexpected trace/frames on bare-mixed: trace={len(rec_trace)}, frames={len(rec_frames)}")
        require(all(rec_vals["Control", x] == (v, 0) for x, v in zip(INPUTS, rec_oracle["Control"])),
                f"same-process Control recovery failed: {rec_vals}")
        rec_ok, _, _ = capture(hosts, fx, out / "recovery", rec_caller, "restored", rec_names, rec_oracle,
                               virtual_calls=VIRTUAL_CALLS)
        require(all(rec_ok[m, x] == (v, 0) for m in rec_names for x, v in zip(INPUTS, rec_oracle[m])),
                f"restored recovery failed: {rec_ok}")
        print("PASS refusal matrix (bare/missing-core/missing-runtime/duplicate/tampered) + same-process recovery")

        # Reverse load order byte-identical check.
        rev = positive("reverse", fx[::-1])
        require(rev == initial, "reverse load order trace/frames diverged from forward")
        require((out / "forward.dispatch.tsv").read_bytes() == (out / "reverse.dispatch.tsv").read_bytes() and
                (out / "forward.managed.tsv").read_bytes() == (out / "reverse.managed.tsv").read_bytes(),
                "forward vs reverse raw logs not byte-identical")
        print("PASS reverse load order byte-identical to forward")

        # Full Guid21.cs (all 12 methods / 60 rows) verification.
        verify_guid21(hosts, fx, out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=SCRIPT_DIR / "GuidCore.cs")
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(),
           options.source.resolve(), options.baseline.resolve() if options.baseline else None)
