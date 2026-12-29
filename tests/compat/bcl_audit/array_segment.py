"""TASK-031/039/054. Verify System.ArraySegment<T> execution via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/array_segment.py --hosts HOSTS --runtime FX --out NEW
Covers int/byte/string constructors (newobj and call), op_Implicit, Empty, Array, Offset, Count,
Slice (1-arg/2-arg), indexer get/set, CopyTo (array/array+index/segment including overlapping
and >16KB BulkMoveWithWriteBarrierBatch), ToArray, Equals/op_Equality/op_Inequality, GetHashCode,
boxing/unboxing/isinst cross-type isolation, GC root preservation, exact exception ParamName/
Message/ActualValue, dual-host parity, strict audit parsing, dependency refusals, unsupported
element types, CoreLib mutation controls, and restored execution.
"""
import argparse
from collections import Counter
import os
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from migration import require
from stream_fixture import caller_arguments, compile_caller

CASES = (
    "IntCore",
    "IntOverlap",
    "ByteCore",
    "StringCore",
    "StringLargeBatchOverlap",
    "BoxingAndHashCode",
    "GcRoots",
    "IntExceptions",
    "ByteExceptions",
    "StringExceptions",
)

# Verified .NET 10.0.14 CoreLib same-image virtual/constrained dispatch slots:
# 3x constrained !!k Object::GetHashCode -> Int32::GetHashCode inside HashCode::Combine<int,int,int>,
# plus standard RuntimeHelpers / TypeHandle slots exercised by Int32::ToString in StringCore/GcRoots.
VIRTUAL_CALLS = frozenset({
    (CORE, "06001576", "IL_0026", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "06001576", "IL_005B", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "06001576", "IL_0090", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "0600812F", "IL_000B", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE, "060080FA", "IL_001C", "060007C3", CORE, "060007C5",
     "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value"),
    (CORE, "06008170", "IL_000A", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
})

# All 20 ArraySegment<T> operations + .cctor + ThrowInvalidOperationIfDefault + key CoreLib helpers.
REQUIRED_ENTERS = {
    "06000CD2": "System.ArraySegment`1::get_Empty",
    "06000CD3": "System.ArraySegment`1::.ctor",
    "06000CD4": "System.ArraySegment`1::.ctor",
    "06000CD5": "System.ArraySegment`1::get_Array",
    "06000CD6": "System.ArraySegment`1::get_Offset",
    "06000CD7": "System.ArraySegment`1::get_Count",
    "06000CD8": "System.ArraySegment`1::get_Item",
    "06000CD9": "System.ArraySegment`1::set_Item",
    "06000CDB": "System.ArraySegment`1::GetHashCode",
    "06000CDC": "System.ArraySegment`1::CopyTo",
    "06000CDD": "System.ArraySegment`1::CopyTo",
    "06000CDE": "System.ArraySegment`1::CopyTo",
    "06000CDF": "System.ArraySegment`1::Equals",
    "06000CE0": "System.ArraySegment`1::Equals",
    "06000CE1": "System.ArraySegment`1::Slice",
    "06000CE2": "System.ArraySegment`1::Slice",
    "06000CE3": "System.ArraySegment`1::ToArray",
    "06000CE4": "System.ArraySegment`1::op_Equality",
    "06000CE5": "System.ArraySegment`1::op_Inequality",
    "06000CE6": "System.ArraySegment`1::op_Implicit",
    "06000CF4": "System.ArraySegment`1::ThrowInvalidOperationIfDefault",
    "06000CF5": "System.ArraySegment`1::.cctor",
    "0600027F": "System.Array::Copy",
    "06000280": "System.Array::CopyImpl",
    "06001EAB": "System.SpanHelpers::Memmove",
    "0600036C": "System.Buffer::BulkMoveWithWriteBarrier",
    "0600036D": "System.Buffer::BulkMoveWithWriteBarrierBatch",
    "06001576": "System.HashCode::Combine",
    "06001589": "System.HashCode::.cctor",
    "0600249B": "System.ThrowHelper::ThrowArraySegmentCtorValidationFailedExceptions",
    "0600247B": "System.ThrowHelper::ThrowInvalidOperationException",
    "0600244B": "System.ThrowHelper::ThrowArgumentException_DestinationTooShort",
}

REQUIRED_SERVICES = {
    "System.Runtime.CompilerServices.RuntimeHelpers::GetHashCode",
    "System.SR::GetResourceString",
    "System.SR::Format",
    "Interop+BCrypt::BCryptGenRandom",
    "System.Buffer::BulkMoveWithWriteBarrierInternal",
    "System.Threading.Thread::FastPollGC",
}

UNSUPPORTED_SOURCE = """using System;
public static class Entry
{
    public static int UIntSeg(int x) { var s = new ArraySegment<uint>(new uint[2]); return (int)s[0] ^ x; }
    public static int SByteSeg(int x) { var s = new ArraySegment<sbyte>(new sbyte[2]); return s[0] ^ x; }
    public static int LongSeg(int x) { var s = new ArraySegment<long>(new long[2]); return (int)s[0] ^ x; }
}
"""

# Exact IL byte patterns inside locked .NET 10.0.14 System.Private.CoreLib.dll
# (each pattern is verified unique in CoreLib before mutation).
MUTATIONS = (
    # ArraySegment`1::.ctor(T[],int,int) 06000CD4: alter ThrowHelper call target
    ("ctor3", "032C0E04038E69350805038E6904593608030405289B24000602037D5402000A02047D5502000A02057D5602000A2A",
              "032C0E04038E69350805038E6904593608030405289C24000602037D5402000A02047D5502000A02057D5602000A2A"),
    # ArraySegment`1::Slice(int,int) 06000CE2: alter ThrowHelper call target
    ("slice2", "02285702000A03027B5602000A350B04027B5602000A035936052853240006027B5402000A027B5502000A035804735B02000A2A",
               "02285702000A03027B5602000A350B04027B5602000A035936052854240006027B5402000A027B5502000A035804735B02000A2A"),
    # ArraySegment`1::GetHashCode 06000CDB: alter HashCode.Combine MethodSpec target
    ("gethash", "027B5402000A2C1D027B5502000A027B5602000A027B5402000A6FF3060006281C02002B2A162A",
                "027B5402000A2C1D027B5502000A027B5602000A027B5402000A6FF3060006281D02002B2A162A"),
    # ArraySegment`1::CopyTo(ArraySegment<T>) 06000CDE: alter ThrowHelper call target
    ("copyseg", "02285702000A0F01285702000A027B5602000A037B5602000A3105284B240006027B5402000A027B5502000A037B5402000A037B5502000A027B5602000A287F0200062A",
                "02285702000A0F01285702000A027B5602000A037B5602000A3105284C240006027B5402000A027B5502000A037B5402000A037B5502000A027B5602000A287F0200062A"),
    # ArraySegment`1::.cctor 06000CF5: change ldc.i4.0 newarr size to ldc.i4.1
    ("cctor", "168D0400001B735E02000A805302000A2A", "178D0400001B735E02000A805302000A2A"),
)


def reference(out, caller):
    # Verify both Tier 1 (default) and Tier 0 (no tiered / no R2R) match identically on .NET 10.0.14.
    cmd = ["dotnet", "exec", "--fx-version", "10.0.14", caller]
    tier1 = subprocess.run(cmd, capture_output=True, check=True, timeout=120)
    env0 = dict(os.environ, DOTNET_TieredCompilation="0", DOTNET_ReadyToRun="0")
    tier0 = subprocess.run(cmd, capture_output=True, check=True, timeout=120, env=env0)
    require(tier1.stdout == tier0.stdout, "oracle Tier 1 / Tier 0 mismatch")
    (out / "oracle.tsv").write_bytes(tier1.stdout)
    (out / "oracle.stderr").write_bytes(tier1.stderr)
    module, mvid = tier1.stderr.decode("utf-8").strip().split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003",
            "unexpected oracle CoreLib")
    rows = [line.split("\t") for line in tier1.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(CASES) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "incomplete oracle rows")
    expected = {name: tuple(map(int, vals)) for _, name, *vals in rows}
    # Sanity check bitmask cases hit every single sub-check bit!
    for exc_name in ("IntExceptions", "ByteExceptions", "StringExceptions"):
        require(expected[exc_name] == tuple(((1 << 22) - 1) ^ x for x in INPUTS),
                exc_name + " did not match all 22 exception/recovery checks")
    require(expected["BoxingAndHashCode"] == tuple(((1 << 23) - 1) ^ x for x in INPUTS),
            "BoxingAndHashCode did not match all 23 checks")
    return expected


def check_run(label, result, expected):
    values, trace, frames = result
    require(all(values[n, x] == (v, 0) for n, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)),
            label + ": value mismatch against .NET 10.0.14 oracle")
    # Ensure ZERO legacy Builtin::Segment native dispatches (10023..10035 range).
    # Only linked dispatches (20000 / 20001) are permitted for ArraySegment operations.
    segment_roots = [f for f in frames if f.row[7].startswith("System.ArraySegment`1::")]
    require(len(segment_roots) > 0, label + ": missing ArraySegment root frames")
    enters = Counter((e.row[6], e.row[7]) for f in frames for e in f.events() if e.event == "enter")
    services = Counter(e.row[7] for f in frames for e in f.events() if e.event == "service")
    throws = Counter(e.row[7] for f in frames for e in f.events() if e.event == "throw")
    for tok, name in REQUIRED_ENTERS.items():
        require(enters[tok, name] > 0, f"{label}: missing CoreLib IL enter {tok} {name}")
    for svc in REQUIRED_SERVICES:
        require(services[svc] > 0, f"{label}: missing CoreLib service {svc}")
    require(sum(throws.values()) > 0, label + ": missing CoreLib throw events")
    # Every ArraySegment-related CoreLib event must come strictly from locked CoreLib.
    for f in segment_roots:
        for e in f.events():
            require(e.row[5] == CORE, f"{label}: non-CoreLib target image {e.row[5]}")
    # Verify NO dispatch trace row calls legacy Builtin::Segment on ArraySegment methods.
    # Legacy Builtin::Segment enum ID is emitted as 10000 + Builtin::Segment; check no Entry::* site
    # invoking an ArraySegment MemberRef dispatched to a 100xx opcode.
    linked_pcs = {(f.row[0], f.row[2], f.row[3]) for f in segment_roots}
    for row in trace:
        if len(row) >= 6 and (row[4], row[5], row[1]) in linked_pcs:
            op = int(row[2], 16)
            require(op < 0x10000 or op in (0x20000, 0x20001),
                    f"{label}: unexpected legacy native dispatch {row}")
    return len(segment_roots), sum(enters.values()), sum(services.values())


def verify(hosts, runtime, out, caller, baseline, source=None):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "ArraySegmentCases", source)
    unsupported = build(out / "unsupported", "UnsupportedElements", UNSUPPORTED_SOURCE,
                        "<UseSharedCompilation>false</UseSharedCompilation>" + PROJECT)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, unsupported, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected = reference(out, caller)
    unsup_expected = {name: (0, 0, 0, 0, 0) for name in ("UIntSeg", "SByteSeg", "LongSeg")}

    def run(label, fx, methods=CASES, executables=hosts, subject=caller, oracle=expected):
        return capture(executables, fx, out, subject, label, methods, oracle, virtual_calls=VIRTUAL_CALLS)

    def refuse(label, fx, subject=caller, methods=("IntCore", "ByteCore", "StringCore"),
               executables=hosts, oracle=expected):
        values, trace, frames = run(label, fx, methods, executables, subject, oracle)
        require(not trace and not frames and all(c == 5 for _, c in values.values()),
                label + " was not rejected cleanly with status=5 before execution")

    if baseline:
        b_vals, _, _ = run("baseline", images, methods=("IntCore", "ByteCore", "StringCore", "IntExceptions"),
                           executables=baseline)
        require(any(c != 0 or v != expected[m][i]
                    for m in ("IntCore", "ByteCore", "StringCore", "IntExceptions")
                    for i, x in enumerate(INPUTS) for v, c in (b_vals[m, x],)),
                "baseline unexpectedly passed all cases")

    normal = run("normal", images)
    n_roots, n_enters, n_svcs = check_run("normal", normal, expected)
    reverse = run("reverse", images[::-1])
    check_run("reverse", reverse, expected)

    # Dependency refusals
    refuse("no-core", images[:1])
    refuse("no-facade", images[1:])
    refuse("duplicate-core", images + images[1:])
    refuse("bare-string", [], methods=("StringCore",))
    refuse("unsupported-elements", images, subject=unsupported,
           methods=("UIntSeg", "SByteSeg", "LongSeg"), oracle=unsup_expected)

    # CoreLib IL mutation controls
    core_bytes = images[1].read_bytes()
    for label, before_hex, after_hex in MUTATIONS:
        before, after = bytes.fromhex(before_hex), bytes.fromhex(after_hex)
        require(len(before) == len(after) and core_bytes.count(before) == 1,
                f"mutation pattern not unique: {label}")
        with tempfile.TemporaryDirectory(dir=out) as work:
            mutated = Path(work) / "System.Private.CoreLib.dll"
            mutated.write_bytes(core_bytes.replace(before, after, 1))
            (out / f"mut-{label}.sha256").write_text(digest(mutated) + "\n", encoding="ascii")
            refuse("mut-" + label, [images[0], mutated],
                   methods=("IntCore", "BoxingAndHashCode", "IntExceptions"))

    # Restored run must still match oracle & audit cleanly
    restored = run("restored", images)
    check_run("restored", restored, expected)
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(CASES) * len(INPUTS)} rows per order, {n_roots} ArraySegment root frames, "
          f"{n_enters} IL enters, {n_svcs} services, all 20 ops + Batch + GC + exceptions + "
          f"refusals + {len(MUTATIONS)} mutations + restored")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArraySegmentCases.cs.in"),
                        help="use a replacement C# fixture (default: %(default)s)")
    parser.add_argument("--caller", type=Path, help="reuse a trusted executable DLL")
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None, args.source.resolve())
