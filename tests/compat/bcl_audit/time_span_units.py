"""Check the twelve single-unit TimeSpan factories against .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/time_span_units.py --hosts HOSTS --runtime FX --out NEW
Requires the .NET 10 SDK and matching x64 plain and audit hosts. Use --source CS for
an external fixture and --baseline HOSTS to prove the previous dispatch on the same
caller. A nonzero exit means a build, execution, provenance or rejection check failed.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from time_span_operators import member
from joint_pe import Image


# These MethodDef RIDs are specific to the digest-checked CoreLib below.
# Each row contains the integral overload, the Double overload and the total.
UNITS = {
    "Days": (0x2539, 0x2532, 0x2527),
    "Hours": (0x253B, 0x2545, 0x2528),
    "Minutes": (0x253D, 0x254A, 0x252C),
    "Seconds": (0x253F, 0x254C, 0x252D),
    "Milliseconds": (0x2541, 0x2548, 0x2529),
    "Microseconds": (0x2544, 0x2549, 0x252A),
}
CASES = {prefix + unit: (row[i], row[2]) for unit, row in UNITS.items()
         for i, prefix in enumerate(("Whole", "Fractional"))}
CASES.update(DoubleLimit=(0x2548, 0x2529), SubTick=(0x2549, 0x252B),
             WholeRange=(0x253F, None), FractionalRange=(0x2532, None))
NAMES = tuple(CASES)
TICKS, CTOR, IS_NAN = 0x251F, 0x251A, 0x120D


def expected():
    for name, (factory, total) in CASES.items():
        for x in INPUTS:
            if name == "WholeRange" and x:
                yield name, factory, (0x2538, 0x2460, 0x22EE), (0x1F56, 0x0CA0), (0x2460,)
                continue
            if name == "FractionalRange":
                if x == 0:
                    yield name, factory, (0x2546, IS_NAN, 0x2468, 0x1F84), (0x1F56, 0x0C87), (0x2468,)
                else:
                    yield name, factory, (0x2546, IS_NAN, 0x2547, 0x2466, 0x22EE), (0x1F56, 0x1C30), (0x2466,)
                continue
            if name.startswith("Whole"):
                chain = (0x2538, 0x2551, CTOR)
            else:
                chain = (0x2546, IS_NAN, 0x2547, IS_NAN)
                # The positive endpoint rounds to 2^63 and reads MaxValue.
                if not (name == "DoubleLimit" and x == 2147483647):
                    chain += (CTOR,)
            yield name, factory, chain, (), ()
            yield name, TICKS, (), (), ()
            if total:
                yield name, total, (), (), ()


def check_frames(frames, traces, caller, sha, core):
    entries = []
    for frame, (name, rid, children, services, throws) in zip(frames, expected(), strict=True):
        entry, source, token, il, operand, image, target, label = frame.row
        body = core.method(target)
        require(entry == "Entry::" + name == caller.method(token).full_name and source == sha and
                image == CORE and target == f"06{rid:06X}" and body.owner == "System.TimeSpan" and
                label == body.full_name and body.ordinary_il(), str(frame.row))
        member(caller, operand, body)
        require(caller.site(token, il, operand)[0][:2] == "28", "expected direct call")
        entries.append([entry, il, "28", operand, entry, token])
        observed = {"enter": [], "service": [], "throw": []}
        for event in frame.events():
            if event.event not in observed or event.row == frame.row:
                continue
            root, source, parent, offset, arg, image, child, full_name = event.row
            method = core.method(child)
            require(root == entry and source == image == CORE and method.full_name == full_name, str(event))
            if event.event == "throw":
                require(parent == child and method.code[int(offset[3:], 16)] == 0x7A, "wrong throw site")
            else:
                core.site(parent, offset, arg)
                require(child == arg and (event.event != "enter" or method.ordinary_il()), str(event))
            observed[event.event].append(int(child[2:], 16))
        require(frame.outcome == ("unwind" if throws else "return") and
                (tuple(observed["enter"]), tuple(observed["service"]), tuple(observed["throw"])) ==
                (children, services, throws), f"{entry} unexpected chain {observed}")
    sites = {(row[0], row[1]) for row in entries}
    require([row for row in traces if tuple(row[:2]) in sites] == entries, "missing call or native fallback")
    print(f"PASS {len(entries)} roots, {len(NAMES) * len(INPUTS)} factories, "
          f"{sum(f.outcome == 'unwind' for f in frames)} exception paths")


def reject_changes(hosts, fx, out, caller, oracle, core):
    original = fx[1].read_bytes()
    code = core.method("06002547").code
    require(original.count(code) == 1 and code[0x31] == 0x7E, "unexpected IntervalFromDoubleTicks")
    token = int.from_bytes(code[0x32:0x36], "little")
    row = token & 0xFFFFFF
    flags, name, signature = core.row(4, row)
    require(token >> 24 == 4 and flags == 0x36 and core.string(name) == "MaxValue" and
            core.blob(signature) == bytes.fromhex("061187a4"), "unexpected TimeSpan.MaxValue")
    fields, stride, widths = core.tables[4]
    _, ticks_name, ticks_signature = core.row(4, row + 2)
    require(core.string(ticks_name) == "_ticks" and core.blob(ticks_signature) == bytes.fromhex("060a"),
            "unexpected ticks field")
    methods, width, _ = core.tables[6]
    require(core.row(6, 0x2538)[1] == 0x100, "unexpected FromUnits")
    changes = (
        ("wrong-field", original.index(code) + 0x32, (token - 1).to_bytes(4, "little"), "DoubleLimit"),
        ("writable", fields + (row - 1) * stride, (flags & ~0x20).to_bytes(2, "little"), "SubTick"),
        ("wrong-type", fields + row * stride - widths[2], ticks_signature.to_bytes(widths[2], "little"), "DoubleLimit"),
        ("helper-flags", methods + (0x2538 - 1) * width + 4, bytes(2), "WholeDays"),
    )
    clone = out / "invalid-time.dll"
    try:
        for group, offset, replacement, case in changes:
            clone.write_bytes(original[:offset] + replacement + original[offset + len(replacement):])
            values, traces, frames = capture(hosts, [fx[0], clone], out, caller, group, (case,), oracle)
            require(not traces and not frames and all(code == 5 for _, code in values.values()),
                    group + " must be rejected before execution")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, baseline, source):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeSpanUnits", source.read_text(encoding="utf-8"), NAMES)
    sha = digest(caller)
    wanted = {(name, x): (result, 0) for name in NAMES for x, result in zip(INPUTS, oracle[name])}
    with closing(Image(caller, sha)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(values == wanted and sum(row[2] == "100CA" for row in traces) == len(wanted) and
                    all(f.row[7].startswith("System.TimeSpan::get_") for f in frames) and
                    len(frames) == sum(1 for _, _, chain, _, _ in expected() if not chain), "unexpected baseline")
        def positive(group, order):
            values, traces, frames = capture(hosts, order, out, caller, group, NAMES, oracle)
            require(values == wanted, "TimeSpan unit mismatch")
            check_frames(frames, traces, client, sha, core)
            return traces, frames

        initial = positive("forward", fx)
        missing, rejected, frames = capture(hosts, fx[:1], out, caller, "without-core", NAMES, oracle)
        log = (out / "without-core.priority_plain.log").read_text(encoding="utf-8")
        require(not rejected and not frames and all(code == 5 for _, code in missing.values()) and
                log.count("assembly: missing identity") >= len(missing), "missing CoreLib did not fail closed")
        reject_changes(hosts, fx, out, caller, oracle, core)
        require(digest(caller) == sha and all(digest(p) == IMAGES[p.name] for p in fx),
                "changed original implementation")
        require(positive("reverse", fx[::-1]) == initial, "changed unit trace after rejection")
        print("PASS 100 rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeSpanUnits.cs"))
    verify(**vars(parser.parse_args()))
