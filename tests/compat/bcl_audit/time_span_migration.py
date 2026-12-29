"""TASK-042/054. Verify System.TimeSpan arithmetic, factories, comparison, equality & hash
run exclusively via original .NET 10.0.14 CoreLib IL with zero native 100CA fallbacks.

python -B tests/compat/bcl_audit/time_span_migration.py --hosts HOSTS --runtime FX --out NEW
Optional: --baseline OLD_HOSTS (e.g. frozenNY19), --recovery-probe EXE, --source CS.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = Path("F:/NovaCLR") if not (HERE.parents[2] / "tools/compat/bcl_audit").exists() else HERE.parents[2]
for extra in (ROOT / "tests/compat/bcl_audit", ROOT / "tools/compat/bcl_audit"):
    if str(extra) not in sys.path:
        sys.path.insert(0, str(extra))

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require


NAMES = (
    "AddOp", "AddMethod", "SubOp", "SubMethod", "NegateOp", "NegateMethod", "PlusOp", "DurationMethod",
    "NegateMinValue", "NegateOpMinValue", "DurationMinValue", "AddOverflow", "SubOverflow",
    "FromTicksCase", "FromSecondsLong", "FromSecondsDouble", "FromMillisLong", "FromMillisDouble",
    "FromUnitsCompound", "CompareAll", "CompareObjectFault", "EqualsAll", "RelationalOps", "HashAndProps",
)

# Expected CoreLib MethodDefs executed directly from Entry::* in TimeSpanMigration.cs.
REQUIRED_CORELIB_RIDS = {
    0x251A,  # .ctor(Int64)
    0x251F,  # get_Ticks
    0x2520, 0x2521, 0x2522, 0x2523, 0x2524, 0x2525, 0x2526,  # Days..Nanoseconds
    0x2529, 0x252D,  # TotalMilliseconds, TotalSeconds
    0x252E,  # Add(TimeSpan)
    0x252F,  # Compare(TimeSpan, TimeSpan)
    0x2530,  # CompareTo(Object)
    0x2531,  # CompareTo(TimeSpan)
    0x2533,  # Duration()
    0x2534,  # Equals(Object)
    0x2535,  # Equals(TimeSpan)
    0x2536,  # Equals(TimeSpan, TimeSpan)
    0x2537,  # GetHashCode()
    0x2539, 0x253B, 0x253D, 0x253F, 0x2541, 0x2542, 0x2544,  # integral + compound factories
    0x2548, 0x254C,  # FromMilliseconds(Double), FromSeconds(Double)
    0x254B,  # Negate()
    0x254D,  # Subtract(TimeSpan)
    0x2551,  # FromTicks(Int64)
    0x256E, 0x256F, 0x2570, 0x2571,  # op_UnaryNegation, op_Subtraction, op_UnaryPlus, op_Addition
    0x2576, 0x2577, 0x2578, 0x2579, 0x257A, 0x257B,  # op_Equality..op_GreaterThanOrEqual
}

EXPECTED_THROW_HELPERS = {
    0x2465,  # ThrowOverflow_NegateTwosCompNum
    0x2466,  # ThrowOverflow_TimeSpanTooLong
    0x2467,  # ThrowOverflow_Duration
    0x2468,  # ThrowArgument_CannotBeNaN
    0x2460,  # ThrowArgumentOutOfRange_TimeSpanTooLong
    0x2530,  # TimeSpan.CompareTo(Object) direct throw
}


def verify_frames(frames, traces, client, caller_hash, core):
    require(not any(row[2] == "100CA" for row in traces), "unexpected native 100CA TimeSpan fallback")
    observed_roots = set()
    observed_throws = Counter()
    outcomes = Counter()
    dispatch_expected = []
    for frame in frames:
        entry, src, caller, site, operand, target, token, label = frame.row
        method = core.method(token)
        caller_full = client.method(caller).full_name
        require(entry.startswith("Entry::") and caller_full.startswith("Entry::") and
                src == caller_hash and target == CORE and method.ordinary_il() and
                label == method.full_name and frame.outcome in ("return", "unwind"), str(frame.row))
        code = bytes.fromhex(client.site(caller, site, operand)[0])
        raw_site = site
        if code.startswith(b"\xfe\x16"):
            require(code[6] == 0x6F and method.name in ("GetHashCode", "Equals"), str(frame.row))
            raw_site = f"IL_{int(site[3:], 16) + 6:04X}"
            opcode = "6F"
        else:
            opcode = f"{code[0]:02X}"
            if opcode == "6F":
                require(method.full_name == "System.String::get_Length", f"unexpected callvirt {label} in {entry}")
            else:
                require(opcode in ("28", "73"), f"unexpected root opcode {opcode} in {entry}")
        dispatch_expected.extend((
            [caller_full, raw_site, opcode, operand, entry, caller],
            [label, site, "20001" if frame.outcome == "unwind" else "20000", token, entry, caller],
        ))
        rid = int(token[2:], 16)
        if method.owner == "System.TimeSpan":
            observed_roots.add(rid)
        for event in frame.events():
            outcomes[event.event] += 1
            if event.row == frame.row or event.event not in ("enter", "service", "throw"):
                continue
            start, esrc, parent, loc, via, dst, child, full = event.row
            body = core.method(child)
            require(start == entry and esrc == dst == CORE and full == body.full_name, str(event))
            if event.event == "throw":
                require(parent == child and body.code[int(loc[3:], 16)] == 0x7A, "invalid throw opcode")
                observed_throws[int(child[2:], 16)] += 1
            else:
                core.site(parent, loc, via)
                require(event.event == "service" or body.ordinary_il(), str(event))
    missing = REQUIRED_CORELIB_RIDS - observed_roots
    require(not missing, f"missing required CoreLib TimeSpan roots: {[hex(x) for x in sorted(missing)]}")
    require(set(observed_throws) == EXPECTED_THROW_HELPERS,
            f"unexpected throw helper set: {[hex(x) for x in sorted(observed_throws)]}")
    sites = {(row[0], row[1]) for row in dispatch_expected}
    actual_dispatch = [row for row in traces if (row[0], row[1]) in sites or row[2] in ("20000", "20001")]
    require(actual_dispatch == dispatch_expected, "dispatch and managed audit events disagree")
    print(f"PASS {len(frames)} roots ({len(observed_roots)} distinct TimeSpan MethodDefs), "
          f"{outcomes['enter']} IL entries, {outcomes['unwind']} unwinds, {outcomes['throw']} throws, 0 native 100CA")


def variants(core, data):
    def find_code(rid):
        code = core.method(f"06{rid:06X}").code
        require(data.count(code) == 1, f"ambiguous body 06{rid:06X}")
        return data.index(code), code

    # 1 & 2: TimeSpan.Compare (0600252F) _ticks field token and ldflda -> ldfld
    cmp_pos, cmp_code = find_code(0x252F)
    require(cmp_code[:3] == bytes.fromhex("0f007c"), "unexpected Compare body")
    ticks_field = int.from_bytes(cmp_code[3:7], "little")
    yield "tamper-compare-field", "CompareAll", (
        data[:cmp_pos + 3] + (ticks_field + 1).to_bytes(4, "little") + data[cmp_pos + 7:]), 5
    yield "tamper-compare-byval", "CompareAll", (
        data[:cmp_pos + 2] + bytes((0x7B,)) + data[cmp_pos + 3:]), 3

    # 3: TimeSpan.op_UnaryNegation (0600256E) ThrowOverflow helper made private (flags 0x0093 -> 0x0091)
    table, stride, _ = core.tables[6]
    throw_flags_at = table + (0x2465 - 1) * stride + 6
    require(data[throw_flags_at:throw_flags_at + 2] == b"\x93\x00", "unexpected ThrowHelper flags")
    yield "tamper-negate-throw-private", "NegateMinValue", (
        data[:throw_flags_at] + b"\x91\x00" + data[throw_flags_at + 2:]), 5

    # 4: IntervalFromDoubleTicks (06002547) MaxValue static field token
    dbl_pos, dbl_code = find_code(0x2547)
    require(dbl_code[0x31] == 0x7E, "unexpected IntervalFromDoubleTicks")
    max_tok = int.from_bytes(dbl_code[0x32:0x36], "little")
    yield "tamper-double-maxvalue", "FromMillisDouble", (
        data[:dbl_pos + 0x32] + (max_tok - 1).to_bytes(4, "little") + data[dbl_pos + 0x36:]), 5

    # 5: TimeSpan.GetHashCode (06002537) virtual reuse-slot -> newslot
    flags_at = table + (0x2537 - 1) * stride + 6
    require(data[flags_at:flags_at + 2] == b"\xc6\x00", "unexpected GetHashCode flags")
    yield "tamper-hash-newslot", "HashAndProps", (
        data[:flags_at] + b"\xc6\x01" + data[flags_at + 2:]), 5

    # 6: TimeSpan.Equals(object) (06002534) unbox.any TimeSpan -> DateTime
    eq_pos, eq_code = find_code(0x2534)
    unbox_span = bytes.fromhex("a5e9010002")
    require(eq_code.count(unbox_span) == 1, "unexpected Equals(object) unbox")
    at = eq_pos + eq_code.index(unbox_span) + 1
    yield "tamper-equals-unbox", "EqualsAll", (
        data[:at] + bytes.fromhex("17010002") + data[at + 4:]), 5


def verify(hosts, runtime, out, source, baseline, recovery_probe):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework digest")
    caller, oracle = reference(out, "TimeSpanMigration", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    wanted = {(n, x): (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])}
    print("TimeSpanMigration.dll", caller_hash)

    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            # Prove pre-migration NY19 silently falls back to native 100CA when Runtime is absent,
            # AND fails message fidelity on overflow/NaN/Infinity/ArgumentOutOfRange paths.
            for label, deps in (("baseline-empty", []), ("baseline-missing-runtime", fx[1:])):
                vals, tr, fr = capture(baseline, deps, out, caller, label, NAMES, oracle)
                n100ca = sum(1 for r in tr if r[2] == "100CA")
                status0 = sum(1 for _, c in vals.values() if c == 0)
                mismatches = sum(1 for k, (v, c) in vals.items() if c == 0 and v != wanted[k][0])
                require(not fr and n100ca >= 300 and status0 >= 110 and mismatches > 0,
                        f"unexpected baseline {label}: frames={len(fr)} 100CA={n100ca} ok={status0} mm={mismatches}")
                print(f"PASS baseline {label} reproduced silent native 100CA={n100ca}, "
                      f"frames=0, executed={status0}, native_msg_mismatches={mismatches}")

        def positive(label, deps):
            vals, tr, fr = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(vals == wanted, f"{label} output mismatch")
            verify_frames(fr, tr, client, caller_hash, core)
            return tr, fr

        def reject(label, deps, names, status, diagnostic=None):
            vals, tr, fr = capture(hosts, deps, out, caller, label, names, oracle)
            require(not tr and not fr and all(code == status for _, code in vals.values()),
                    f"{label} did not fail closed with status={status}")
            if diagnostic:
                log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
                require(log.count(diagnostic) == len(vals),
                        f"{label} expected {len(vals)} '{diagnostic}' diagnostics")
            print(f"PASS {label} rejected {len(vals)} rows before dispatch (status={status})")

        initial = positive("forward", fx)
        reject("empty", [], NAMES, 5, "unbound external method")
        reject("missing-core", fx[:1], NAMES, 5, "assembly: missing identity")
        reject("missing-runtime", fx[1:], NAMES, 5, "unbound external method")
        reject("duplicate", [*fx, fx[1]], ("AddOp", "FromSecondsDouble", "HashAndProps"), 5,
               "assembly: ambiguous identity")

        clone = out / "invalid-timespan.dll"
        try:
            for label, name, patched, status in variants(core, fx[1].read_bytes()):
                clone.write_bytes(patched)
                reject(label, [fx[0], clone], (name,), status)
        finally:
            clone.unlink(missing_ok=True)

        require(digest(caller) == caller_hash and all(digest(p) == IMAGES[p.name] for p in fx),
                "original images modified during test")
        require(positive("reverse", fx[::-1]) == initial, "reverse load changed dispatch or events")

    if recovery_probe:
        oracle_tsv = out / "TimeSpanMigration.oracle.tsv"
        proc = subprocess.run([recovery_probe, *fx, caller, oracle_tsv],
                              capture_output=True, timeout=180)
        (out / "recovery_probe.log").write_bytes(proc.stdout + proc.stderr)
        output = proc.stdout.decode("utf-8", errors="replace")
        require(proc.returncode == 0 and output.count("PASS phase") == 4,
                f"same-context recovery probe failed (rc={proc.returncode}):\n{output}\n"
                f"{proc.stderr.decode('utf-8', errors='replace')}")
        print(output.strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeSpanMigration.cs"))
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--recovery-probe", type=Path)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.source, args.baseline, args.recovery_probe)
