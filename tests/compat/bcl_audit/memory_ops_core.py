"""TASK-031/054. Verify System.Memory<T>, ReadOnlyMemory<T> & MemoryExtensions.AsMemory via CoreLib IL.

python -B tests/compat/bcl_audit/memory_ops_core.py --hosts HOSTS --runtime FX --out NEW [--baseline-hosts FROZEN]
"""
import argparse
from collections import Counter
import csv
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
AUDIT_DIR = ROOT / "tests/compat/bcl_audit"
TOOLS_DIR = ROOT / "tools/compat/bcl_audit"
if str(AUDIT_DIR) not in sys.path:
    sys.path.insert(0, str(AUDIT_DIR))
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from external_cases import build
from linked_events import parse_events
from memory_array import SNAPSHOT_CALLS
from migration import require, run
from scalar_cases import args, framework

MEMORY_SHA = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
# Constrained callvirt Object::GetHashCode (060006F3) -> Int32::GetHashCode (0600165D)
# inside System.HashCode::Combine<T1,T2,T3> (06001576) in pinned .NET 10.0.14 CoreLib.
HASH_VIRTUAL_CALLS = SNAPSHOT_CALLS | {
    (CORE, "06001576", pc, "060006F3", CORE, "0600165D", "System.Int32::GetHashCode")
    for pc in ("IL_0026", "IL_005B", "IL_0090")
}
CASES = (
    "IntCoreOps",
    "ByteCoreOps",
    "CharArrayOps",
    "StringAsMemoryOps",
    "ObjectMemoryOps",
    "CovariantArrayOps",
    "EqualsAndHashOps",
    "BoundsExceptionsOps",
    "GcRootingOps",
    "GenericClosedOps",
)
# Bare-load safe subset (no CoreLib loaded: excludes CoreLib ParamName, Array.Empty<byte/object>,
# and new ObjectMemory/Span<object> CoreLib-IL-only operations, per ADR-0008 zero new native fallbacks)
BARE_CASES = (
    "CovariantArrayOps",
    "EqualsAndHashOps",
)


def read_tsv(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.reader(stream, delimiter="\t"))


def invoke(hosts, images, caller, out, label, selected, rejected=False):
    cases = out / (label + ".tsv")
    cases.write_text("".join("\t".join(row) + "\n" for row in selected), encoding="ascii")
    dispatch = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    logs = []
    for name, traces in (("priority_plain", []), ("bcl_audit_host", [dispatch, managed])):
        output = run(hosts / (name + ".exe"), *args(images), caller, cases, *traces, status=int(rejected))
        (out / (label + "." + name + ".log")).write_bytes(output.encode("utf-8"))
        logs.append(output.splitlines())
    require(logs[0] == logs[1], label + " host disagreement")
    n = len(selected)
    counts = f"NovaCLR priority methods={n} rows={n * 5} exceptions=0"
    if rejected:
        require(not dispatch.read_bytes() and not managed.read_bytes(), label + " reached execution")
        errors = [
            f"{owner}::{name} input={x} expected={v} actual=-2147483648 status=5"
            for owner, name, *values in selected
            for x, v in zip(INPUTS, values)
        ]
        observed = [line for line in logs[0] if not line.startswith("  invoke: ")]
        require(observed == [counts, *errors], label + " wrong rejection")
    else:
        passed = [f"PASS {row[0]}::{row[1]} 5" for row in selected]
        require(logs[0] == [*passed, counts], label + " mismatched rows")
    return read_tsv(dispatch), read_tsv(managed), dispatch, managed


def check_audit(caller_sha, dispatch, managed_rows):
    # 1. Zero legacy native MemoryView (1008A) hits across ALL migrated operations!
    legacy = Counter(row[2] for row in dispatch if len(row) >= 4 and row[2] == "1008A")
    require(not legacy, f"legacy Builtin::MemoryView 1008A observed: {dict(legacy)}")

    # 2. Parse full balanced managed event trees via canonical linked_events.parse_events
    frames = list(parse_events(managed_rows, virtual_calls=HASH_VIRTUAL_CALLS))
    require(len(frames) > 0, "no managed CoreLib frames observed")

    root_methods = Counter()
    all_enters = Counter()
    all_throws = Counter()
    all_services = Counter()
    for frame in frames:
        require(frame.row[1] == caller_sha and frame.row[5] == CORE, f"unexpected caller/core: {frame.row}")
        root_methods[frame.row[7]] += 1
        for ev in frame.events():
            require(ev.row[5] == CORE, f"non-CoreLib nested event: {ev.row}")
            if ev.event == "enter":
                all_enters[ev.row[7]] += 1
            elif ev.event == "throw":
                all_throws[ev.row[7]] += 1
            elif ev.event == "service":
                all_services[ev.row[7]] += 1

    # 3. Verify EVERY required CoreLib root & nested helper actually executed original IL!
    required_roots = (
        "System.Memory`1::.ctor",
        "System.Memory`1::get_Empty",
        "System.Memory`1::get_Length",
        "System.Memory`1::get_IsEmpty",
        "System.Memory`1::get_Span",
        "System.Memory`1::Slice",
        "System.Memory`1::CopyTo",
        "System.Memory`1::TryCopyTo",
        "System.Memory`1::ToArray",
        "System.Memory`1::Equals",
        "System.Memory`1::GetHashCode",
        "System.ReadOnlyMemory`1::.ctor",
        "System.ReadOnlyMemory`1::get_Empty",
        "System.ReadOnlyMemory`1::get_Length",
        "System.ReadOnlyMemory`1::get_IsEmpty",
        "System.ReadOnlyMemory`1::get_Span",
        "System.ReadOnlyMemory`1::Slice",
        "System.ReadOnlyMemory`1::CopyTo",
        "System.ReadOnlyMemory`1::TryCopyTo",
        "System.ReadOnlyMemory`1::ToArray",
        "System.ReadOnlyMemory`1::Equals",
        "System.ReadOnlyMemory`1::GetHashCode",
        "System.MemoryExtensions::AsMemory",
        "System.MemoryExtensions::CopyTo",
        "System.Span`1::get_Item",
        "System.Span`1::Slice",
        "System.Span`1::op_Implicit",
    )
    for name in required_roots:
        require(root_methods[name] > 0, f"missing CoreLib root: {name}")

    required_nested = (
        "System.Buffer::Memmove",
        "System.SpanHelpers::Memmove",
        "System.Buffer::BulkMoveWithWriteBarrier",
        "System.HashCode::Combine",
        "System.HashCode::MixEmptyState",
        "System.HashCode::QueueRound",
        "System.HashCode::MixFinal",
        "System.HashCode::.cctor",
        "System.Numerics.BitOperations::RotateLeft",
        "System.Runtime.CompilerServices.RuntimeHelpers::GetHashCode",
        "System.Int32::GetHashCode",
        "System.Type::get_IsValueType",
        "System.Type::op_Inequality",
        "System.Object::GetType",
        "System.Index::GetOffset",
        "System.Range::GetOffsetAndLength",
        "System.Array::Empty",
    )
    for name in required_nested:
        require(all_enters[name] > 0, f"missing nested CoreLib IL: {name}")

    required_throws = (
        "System.ThrowHelper::ThrowArgumentException_DestinationTooShort",
        "System.ThrowHelper::ThrowArgumentOutOfRangeException",
        "System.ThrowHelper::ThrowArgumentNullException",
        "System.ThrowHelper::ThrowArrayTypeMismatchException",
        "System.ThrowHelper::ThrowIndexOutOfRangeException",
        "System.Range::ThrowArgumentOutOfRangeException",
    )
    for name in required_throws:
        require(all_throws[name] > 0, f"missing CoreLib throw: {name}")

    require(all_services["System.Buffer::BulkMoveWithWriteBarrierInternal"] > 0, "missing object bulk move service")
    require(all_services["System.Runtime.CompilerServices.RuntimeHelpers::TryGetHashCode"] > 0, "missing TryGetHashCode service")
    return len(frames), sum(all_enters.values()), sum(all_throws.values())


def verify(hosts, runtime, out, baseline=None, source=None, caller=None, context_host=None):
    out.mkdir(parents=True)
    facade, core = framework(runtime)
    memory = runtime / "System.Memory.dll"
    require(digest(facade) == IMAGES["System.Runtime.dll"] and digest(core) == CORE and digest(memory) == MEMORY_SHA,
            "unexpected .NET 10.0.14 framework digest")
    full = [facade, core, memory]
    if caller is None:
        src_path = source or Path(__file__).with_name("MemoryOpsCore.cs")
        caller = build(out / "client", "MemoryOpsCoreClient", src_path.read_text(encoding="utf-8"),
                       "<OutputType>Exe</OutputType>" + PROJECT)
    caller_sha = digest(caller)

    oracle_bytes = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=90)
    (out / "oracle.tsv").write_bytes(oracle_bytes)
    rows = read_tsv(out / "oracle.tsv")
    require(tuple(r[1] for r in rows) == CASES and all(len(r) == 7 and r[0] == "MemoryOpsCore" for r in rows),
            "incomplete oracle output")

    # 1. Baseline comparison on frozenNY20 (optional)
    if baseline:
        base_tsv = out / "baseline.tsv"
        base_tsv.write_bytes(oracle_bytes)
        b_disp = out / "baseline.dispatch.tsv"
        b_mng = out / "baseline.managed.tsv"
        proc = subprocess.run(
            [str(baseline / "bcl_audit_host.exe"), *args(full), str(caller), str(base_tsv), str(b_disp), str(b_mng)],
            capture_output=True, text=True, timeout=90,
        )
        require(proc.returncode == 1 and "status=5" in proc.stderr, "baseline unexpectedly succeeded")
        base_legacy = sum(1 for ln in b_disp.read_text(encoding="utf-8").splitlines() if "\t1008A\t" in ln)
        print(f"BASELINE frozenNY20: rc={proc.returncode} status=5_rows={proc.stderr.count('status=5')} legacy_1008A={base_legacy}")

    # 2. Full-framework positive run (forward load order)
    disp, mng, _, _ = invoke(hosts, full, caller, out, "full", rows)
    n_roots, n_enters, n_throws = check_audit(caller_sha, disp, mng)

    # 3. Reverse load order byte-identical
    rev_disp, rev_mng, _, _ = invoke(hosts, full[::-1], caller, out, "reverse", rows)
    require((rev_disp, rev_mng) == (disp, mng), "reverse load order changed dispatch or managed events")

    # 4. Bare-load standalone compatibility (no framework assemblies loaded)
    bare_rows = [r for r in rows if r[1] in BARE_CASES]
    _, bare_mng, _, _ = invoke(hosts, [], caller, out, "bare", bare_rows)
    require(not bare_mng, "unexpected CoreLib events in bare-load mode")

    # 5. Pre-exec refusals (missing deps, duplicate CoreLib, tampered CoreLib IL / SHA-256)
    probes = [r for r in rows if r[1] in ("IntCoreOps", "ObjectMemoryOps", "StringAsMemoryOps", "EqualsAndHashOps")]
    for label, imgs in (
        ("no-core", [facade, memory]),
        ("no-facade", [core, memory]),
        ("only-memory", [memory]),
        ("only-facade", [facade]),
        ("dup-core", [facade, core, core, memory]),
    ):
        invoke(hosts, imgs, caller, out, label, probes, rejected=True)

    with tempfile.TemporaryDirectory(dir=out) as work:
        raw_core = core.read_bytes()
        # Mutate Memory<T>.Equals(Memory<T>) IL (06001945) & CoreLib SHA-256
        sig = bytes.fromhex("027B5A07000A037B5A07000A331D")
        require(raw_core.count(sig) == 1, "ambiguous Memory.Equals IL pattern")
        tampered = Path(work) / "System.Private.CoreLib.dll"
        tampered.write_bytes(raw_core.replace(sig, sig[:-1] + b"\x1c"))
        invoke(hosts, [facade, tampered, memory], caller, out, "tampered-core", probes, rejected=True)
        if context_host:
            ctx_out = run(context_host, facade, core, memory, tampered, caller, out / "oracle.tsv", status=0)
            (out / "context.log").write_bytes(ctx_out.encode("utf-8"))
            require("PASS memory_ops_context:" in ctx_out, "context recovery probe failed")

    # 6. Recovery after refusals (byte-identical to initial full run)
    rec_disp, rec_mng, _, _ = invoke(hosts, full, caller, out, "restored", rows)
    require((rec_disp, rec_mng) == (disp, mng), "recovery run drifted")

    print(
        f"PASS MemoryOpsCore {len(rows)} methods (50 rows/host), {n_roots} CoreLib roots, "
        f"{n_enters} enters, {n_throws} throws, 0 legacy 1008A, bare-load {len(bare_rows)} methods, "
        f"6 pre-exec refusals, reverse & recovery identical"
        + (", C ABI same-context recovery PASS" if context_host else "")
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline-hosts", type=Path)
    parser.add_argument("--source", type=Path)
    parser.add_argument("--caller", type=Path)
    parser.add_argument("--context-host", type=Path)
    opts = parser.parse_args()
    verify(
        opts.hosts.resolve(),
        opts.runtime.resolve(),
        opts.out.resolve(),
        opts.baseline_hosts.resolve() if opts.baseline_hosts else None,
        opts.source.resolve() if opts.source else None,
        opts.caller.resolve() if opts.caller else None,
        opts.context_host.resolve() if opts.context_host else None,
    )
