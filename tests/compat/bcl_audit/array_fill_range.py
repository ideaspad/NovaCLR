"""Audit closed Array.Fill<T>(T[], T, int, int) calls against x64 .NET 10.0.14 and both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require


FILL = "060002BF"
FILL_SIG = "100104011d1e001e000808"
VIRTUAL_CALLS = frozenset({
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
})


def run_verified(hosts, fx, out, caller, group, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, group, tuple(oracle), oracle,
                                    virtual_calls=VIRTUAL_CALLS)
    for name, expected in oracle.items():
        for x, want in zip(INPUTS, expected, strict=True):
            require(values[name, x] == (want, 0), f"{group} {name} {x} {values[name, x]}")
    return trace, frames
CASES = (
    "PrimitivesSmall",
    "PrimitivesWide",
    "UnmanagedStruct",
    "TrackedStructRoots",
    "Strings",
    "ObjectExact",
    "ClassExactAndClosed",
    "CovariantSuccess",
    "CovariantMismatchAndRecover",
    "NullAndBoundsAndRecover",
    "DegenerateAndEmpty",
    "LoopTails",
)

# Expected (kind, count_or_fault) per Array.Fill<T>(T[], T, int, int) call in each entry.
# kind: "val" (unmanaged value type), "tracked" (struct containing GC refs),
#       "ref" (exact reference vector), "cov" (covariant reference vector),
#       "null" / "start" / "count" / "mismatch" (managed throws).
EXPECTED = {
    "PrimitivesSmall": [("val", 8), ("val", 4), ("val", 17), ("val", 3), ("val", 8), ("val", 4)],
    "PrimitivesWide": [("val", 23), ("val", 3), ("val", 4), ("val", 3), ("val", 3), ("val", 3)],
    "UnmanagedStruct": [("val", 10), ("val", 3)],
    "TrackedStructRoots": [("tracked", 4), ("tracked", 4)],
    "Strings": [("ref", 4), ("ref", 2)],
    "ObjectExact": [("ref", 3), ("ref", 3), ("ref", 2), ("ref", 4)],
    "ClassExactAndClosed": [("ref", 4), ("ref", 4), ("ref", 3)],
    "CovariantSuccess": [("cov", 3), ("cov", 0), ("cov", 3), ("cov", 2), ("cov", 0), ("cov", 2)],
    "CovariantMismatchAndRecover": [
        ("mismatch", 0), ("mismatch", 0), ("mismatch", 0), ("cov", 2), ("cov", 2),
    ],
    "NullAndBoundsAndRecover": [
        ("null", 0), ("null", 0),
        ("start", 0), ("start", 0), ("start", 0),
        ("count", 0), ("count", 0), ("count", 0), ("count", 0), ("count", 0),
        ("start", 0),
        ("val", 2), ("val", 1),
    ],
    "DegenerateAndEmpty": [
        ("val", 0), ("val", 0), ("ref", 0), ("ref", 0), ("val", 0), ("val", 0), ("count", 0),
    ],
    "LoopTails": [("val", n) for n in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 15, 16, 17, 23)],
}

THROW_ORIGINS = {
    "null": ("06002473", "IL_000B"),
    "start": ("06002458", "IL_0007"),
    "count": ("0600245A", "IL_0008"),
    "mismatch": (FILL, "IL_0050"),
}


def native_fills(trace):
    return Counter(r[0] for r in trace if r[2] == "10043")


def check_frame(frame, owner, kind, count):
    nested = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in nested), "foreign Array.Fill edge")
    entered = Counter(e.row[6] for e in nested if e.event == "enter")
    services = Counter(e.row[6] for e in nested if e.event == "service")
    throws = [e.row[2:4] for e in nested if e.event == "throw"]
    if kind in ("null", "start", "count"):
        require(frame.outcome == "unwind", f"expected unwind for {kind}")
        require(throws == [THROW_ORIGINS[kind]], f"wrong throw origin {kind}: {throws}")
        require(not entered["06000A81"] and not entered["060006EB"] and
                not entered["06001E78"] and not entered["06001EBC"],
                f"{kind} guard continued past fault")
        return
    if kind == "mismatch":
        require(frame.outcome == "unwind", "expected unwind for covariant mismatch")
        require(throws == [THROW_ORIGINS["mismatch"]], f"wrong mismatch throw origin: {throws}")
        require(entered["06000ACC"] == 1 and entered["060006EB"] == 1 and entered["06000B36"] == 1 and
                entered["06000B35"] == 1 and not entered["06001E78"] and not entered["06001EBC"],
                "covariant mismatch took wrong path")
        return
    require(frame.outcome == "return" and not throws, f"unexpected unwind on {kind}")
    require(entered["06000ACC"] == 1 and entered["06000880"] == 1 and entered["0600814C"] == 1,
            f"missing IsValueType IL path on {kind}")
    if kind == "cov":
        require(entered["060006EB"] == 1 and entered["060006FC"] == 1 and entered["06008166"] == 1 and
                entered["06000B36"] == 1 and entered["06000B35"] == 1 and
                services["0600811B"] == 1 and services["0600835F"] == 1,
                "missing covariant runtime type check IL")
        require(not entered["06001E78"] and not entered["06001E85"] and not entered["06001EBC"],
                "covariant fill entered Span<T>.Fill")
        return
    if kind == "ref":
        require(entered["060006EB"] == 1 and entered["06000B36"] == 1 and entered["06000B35"] == 1,
                "exact reference fill skipped GetType/op_Inequality")
    else:
        require(not entered["060006EB"] and not entered["06000B36"],
                f"value-type fill ({kind}) called Object.GetType")
    require(services["06007BA9"] == 1 and entered["06001E78"] == 1 and
            entered["06001E85"] == 1 and entered["06001EBC"] == 1 and services["06008134"] == 1,
            f"missing Span.Fill / SpanHelpers.Fill path on {kind}")
    if kind == "val":
        require(services["06002E19"] == 1, "unmanaged value fill skipped Vector.IsHardwareAccelerated")
    else:
        require(not services["06002E19"], f"{kind} fill queried Vector.IsHardwareAccelerated")
    span_adds = sum(1 for e in nested if e.event == "service" and e.row[2] == "06001EBC" and e.row[6] == "06008364")
    require(span_adds == count, f"wrong SpanHelpers.Fill Unsafe.Add count for {kind}: {span_adds} vs {count}")


def audit(image, caller_hash, trace, frames):
    require(not native_fills(trace), f"unexpected native Array.Fill: {native_fills(trace)}")
    selected = [f for f in frames if f.row[6] == FILL]
    expected = [(name, step) for name in CASES for _ in INPUTS for step in EXPECTED[name]]
    require(len(selected) == len(expected), f"frame count mismatch {len(selected)} vs {len(expected)}")
    calls, exits, specs = [], [], {}
    for f, (name, (kind, count)) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        require(root == "Entry::" + name and source == caller_hash and target == CORE and
                token == FILL and full == "System.Array::Fill" and operand.startswith("2B"),
                f"wrong Array.Fill binding {name} {f.row}")
        raw, ref = image.site(method, pc, operand)
        require(raw.startswith("28") and ref[0] == "Fill" and ref[1] == FILL_SIG,
                f"wrong caller MethodSpec {name} {ref}")
        specs.setdefault(ref[2], operand)
        calls.append((image.method(method).full_name, pc, "28", operand, root, method))
        exits.append((full, pc, "20001" if kind in THROW_ORIGINS else "20000", token, root, method))
        check_frame(f, caller_hash, kind, count)
    starts = set(calls)
    require([tuple(r) for r in trace if tuple(r) in starts] == calls and
            [tuple(r) for r in trace if r[2] in ("20000", "20001") and r[3] == FILL] == exits,
            "unpaired Array.Fill dispatch/exit trace")
    require(sum(r[2] == "10079" for r in trace) == 70,
            f"unexpected GC.Collect count: {sum(r[2] == '10079' for r in trace)}")
    return specs


def mutate_core_fill_il(core_path, out):
    core = Image(core_path, CORE)
    try:
        rva = core.row(6, int(FILL[2:], 16))[0]
        pos = core.offset(rva)
        head = core.data[pos]
        start = pos + 1 if (head & 3) == 2 else pos + 4 * (core.u16(pos) >> 12)
        require(core.data[start] == 0x02, f"unexpected Array.Fill first opcode: {core.data[start]:02x}")
        data = bytearray(core.data)
        data[start] = 0x00  # ldarg.0 -> nop (breaks stack/verifier in CoreLib Array.Fill)
    finally:
        core.close()
    changed = out / "bad_core" / core_path.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def mutate_sig_uint(image, operand, out, caller):
    member = image.row(43, int(operand[2:], 16))[0] >> 1
    at = image.streams["#Blob"][0] + image.row(10, member)[2]
    data = bytearray(image.data)
    size = len(FILL_SIG) // 2
    require(data[at] == size and data[at + size] == 8, "unexpected Fill signature blob")
    data[at + size] = 9  # count: Int32 -> UInt32
    changed = out / "bad_sig" / caller.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def mutate_spec_tag(image, operand, old_tag, new_tag, label, out, caller):
    at = image.streams["#Blob"][0] + image.row(43, int(operand[2:], 16))[1]
    data = bytearray(image.data)
    require(data[at:at + 4] == bytes([3, 0x0a, 1, old_tag]), f"unexpected MethodSpec blob for {label}")
    data[at + 3] = new_tag
    changed = out / label / caller.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source, baseline=None):
    out.mkdir(parents=True)
    loads = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in loads), "unexpected framework images")
    caller, rows = reference(out, "ArrayFillRange", source.read_text(encoding="utf-8"), CASES)
    caller_hash = digest(caller)

    # Verify GC oracle observed retention and reclamation in tracked struct and class cases.
    for x, v in zip(INPUTS, rows["TrackedStructRoots"], strict=True):
        # bits = 1+2+4+8+16 = 31; result = 31*13 + x + (x+55)
        expected_v = (31 * 13 + x + (x + 55)) & 0xFFFFFFFF
        require((v & 0xFFFFFFFF) == expected_v, f"tracked GC oracle mismatch {x}: {v}")

    if baseline:
        actual, trace, frames = capture(baseline, loads, out, caller, "baseline", CASES, rows)
        require(not any(f.row[6] == FILL for f in frames), "baseline unexpectedly executed CoreLib Array.Fill")
        require(actual["PrimitivesSmall", 0][1] == 5 and actual["TrackedStructRoots", 0][1] == 5,
                "baseline did not fail on non-Int32 Array.Fill")

    image = Image(caller, caller_hash)
    try:
        specs = None
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run_verified(hosts, fx, out, caller, label, rows)
            specs = audit(image, caller_hash, trace, frames)

        # Negative refusal tests: tampered signature, tampered CoreLib IL, and
        # mismatched MethodSpec element types (with same-context recovery).
        bad_sig = mutate_sig_uint(image, specs["0a0108"], out, caller)
        actual, trace, frames = capture(hosts, loads, out, bad_sig, "bad_sig", ("LoopTails",), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(not trace and not frames and all(actual["LoopTails", x][1] == 5 for x in INPUTS),
                "tampered UInt32 count signature was accepted")

        bad_core = mutate_core_fill_il(loads[1], out)
        actual, trace, frames = capture(hosts, [loads[0], bad_core], out, caller, "bad_core",
                                        ("LoopTails", "PrimitivesSmall"), rows, virtual_calls=VIRTUAL_CALLS)
        require(not native_fills(trace) and not frames and
                all(actual[n, x][1] == 5 for n in ("LoopTails", "PrimitivesSmall") for x in INPUTS),
                "tampered CoreLib Array.Fill IL was accepted or fell back to native")

        bad_float = mutate_spec_tag(image, specs["0a010c"], 0x0c, 0x08, "bad_float", out, caller)
        actual, trace, frames = capture(hosts, loads, out, bad_float, "bad_float",
                                        ("PrimitivesWide", "LoopTails"), rows, virtual_calls=VIRTUAL_CALLS)
        require(all(actual["PrimitivesWide", x][1] == 3 for x in INPUTS),
                "float[] accepted Int32 MethodSpec")
        require(all(actual["LoopTails", x] == (rows["LoopTails"][i], 0) for i, x in enumerate(INPUTS)),
                "same-context recovery after bad_float refusal failed")
        require(len([f for f in frames if f.row[6] == FILL]) == 14 * len(INPUTS) and not native_fills(trace),
                "same-context recovery after bad_float did not execute CoreLib Array.Fill")

        bad_uint = mutate_spec_tag(image, specs["0a0109"], 0x09, 0x08, "bad_uint", out, caller)
        actual, trace, frames = capture(hosts, loads, out, bad_uint, "bad_uint",
                                        ("PrimitivesWide", "PrimitivesSmall"), rows, virtual_calls=VIRTUAL_CALLS)
        require(all(actual["PrimitivesWide", x][1] == 3 for x in INPUTS),
                "uint[] accepted Int32 MethodSpec")
        require(all(actual["PrimitivesSmall", x] == (rows["PrimitivesSmall"][i], 0) for i, x in enumerate(INPUTS)),
                "same-context recovery after bad_uint refusal failed")
        require(len([f for f in frames if f.row[6] == FILL]) == 6 * len(INPUTS) and not native_fills(trace),
                "same-context recovery after bad_uint did not execute CoreLib Array.Fill")
    finally:
        image.close()

    # Without CoreLib: non-Int32 entries refuse cleanly with status 5 and zero frames,
    # and pure Int32 LoopTails recovers in the same context via legacy native 10043.
    actual, trace, frames = capture(hosts, [], out, caller, "without_core",
                                    ("PrimitivesSmall", "TrackedStructRoots", "ClassExactAndClosed", "LoopTails"),
                                    rows, virtual_calls=VIRTUAL_CALLS)
    require(not frames, "without-core emitted original frames")
    require(all(actual["LoopTails", x] == (rows["LoopTails"][i], 0) for i, x in enumerate(INPUTS)),
            "legacy Int32 Array.Fill regressed without CoreLib")
    require(native_fills(trace) == {"Entry::LoopTails": 14 * len(INPUTS)},
            f"unexpected without-core native fills: {native_fills(trace)}")
    for name in ("PrimitivesSmall", "TrackedStructRoots", "ClassExactAndClosed"):
        require(all(actual[name, x][1] == 5 for x in INPUTS), f"without-core {name} did not refuse with status 5")

    total_calls = sum(len(v) for v in EXPECTED.values()) * len(INPUTS)
    print(f"PASS per order 60 values, {len(specs)} closed MethodSpecs, {total_calls} CoreLib Array.Fill calls, GC roots, covariance, bounds, tampered-CoreLib refusals & recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArrayFillRange.cs.in"))
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.source.resolve(), args.baseline.resolve() if args.baseline else None)
