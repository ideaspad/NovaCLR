"""Audit TimeSpan component constructors, factories and both halves of each total on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/time_span_precision.py --hosts HOSTS --runtime FX --out NEW
Optional --source CS selects an external fixture. Pass --baseline OLD_HOSTS to reproduce WideDays.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require
from time_span_operators import member
from time_span_parts import factory


# Framework MethodDef RIDs apply only to the checked CoreLib below.
THREE, FOUR, FIVE, SIX = range(0x251B, 0x251F)
CHAINS = {THREE: (0x2552,), FOUR: (FIVE, SIX), FIVE: (SIX,), SIX: ()}
TOTALS = {
    "Days": (THREE, 0x2527), "Hours": (FOUR, 0x2528), "Minutes": (FIVE, 0x252C),
    "Seconds": (SIX, 0x252D), "Milliseconds": (0x2551, 0x2529),
    "Microseconds": (0x2549, 0x252A), "Nanoseconds": (0x2540, 0x252B),
}
RANGES = {"RangeHours": THREE, "RangeDays": FOUR, "Endpoints": SIX, "WideDays": SIX}
NAMES = tuple(unit + half for unit in TOTALS for half in ("Low", "High")) + tuple(RANGES)
BITS = 0x0D49


def constructor(site, rid, overflow=False):
    if overflow:
        return site, rid, CHAINS[rid] + (0x2460, 0x22EE), (0x1F56, 0x0CA0), (0x2460,)
    return site, rid, CHAINS[rid], (), ()


def roots(name, x):
    if name in RANGES:
        overflow = name != "WideDays" and x in (-2147483648, 2147483647)
        yield constructor(name, RANGES[name], overflow)
        if name == "WideDays":
            yield factory(name, "Days", -1 if x < 0 else 1)
        elif overflow:
            if name != "Endpoints":
                return
            yield name, 0x2544, (0x2538, 0x2551, 0x251A), (), ()
        for _ in range(2):
            yield "Fold", 0x251F, (), (), ()
        return
    unit = name.removesuffix("High").removesuffix("Low")
    setup, total = TOTALS[unit]
    if setup in CHAINS:
        yield constructor(unit, setup)
    elif setup == 0x2551:
        yield unit, setup, (0x251A,), (), ()
    elif setup == 0x2549:
        yield unit, setup, (0x2546, 0x120D, 0x2547, 0x120D, 0x251A), (), ()
    else:
        yield factory(unit, "Seconds")
    yield unit, total, (), (), ()
    yield unit, BITS, (), (0x8369,), ()


def check_frame(frame, entry, expected, client, caller_hash, core):
    site, rid, calls, services, throws = expected
    root, source, token, il, operand, image, callee, label = frame.row
    body = core.method(callee)
    require(root == entry and source == caller_hash and client.method(token).full_name == "Entry::" + site and
            image == CORE and callee == f"06{rid:06X}" and label == body.full_name and body.ordinary_il(),
            str(frame.row))
    opcode = client.site(token, il, operand)[0][:2]
    require(opcode == ("73" if rid in CHAINS and site not in ("Hours", "Seconds") else "28"), "wrong opcode")
    if rid == BITS:
        owner, name, sig = client.row(10, int(operand[2:], 16))
        scope, type_name, ns = client.row(1, owner >> 3)
        require(operand.startswith("0A") and owner & 7 == 1 and scope & 3 == 2 and
                client.string(client.row(35, scope >> 2)[6]) == "System.Runtime" and
                client.string(ns) == "System" and client.string(type_name) == "BitConverter" and
                client.string(name) == body.name == "DoubleToInt64Bits" and
                client.blob(sig) == body.signature == bytes.fromhex("00010a0d"), "wrong precision probe")
    else:
        require(body.owner == "System.TimeSpan", "wrong duration owner")
        member(client, operand, body)
    events = {"enter": [], "service": [], "throw": []}
    for event in frame.events():
        if event.event in ("return", "unwind") or event.row == frame.row:
            continue
        origin, library, parent, offset, arg, target, child, full_name = event.row
        method = core.method(child)
        require(event.event in events and origin == entry and library == target == CORE and
                method.full_name == full_name, str(event))
        if event.event == "throw":
            require(child == parent and method.code[int(offset[3:], 16)] == 0x7A, "wrong throw site")
        else:
            _, signature = core.site(parent, offset, arg)
            if arg.startswith("2B"):
                require(parent == "06000D49" and child == "06008369" and event.event == "service" and
                        signature == ("BitCast", "1002011e011e00", "0a020d0a") and
                        core.row(43, int(arg[2:], 16))[0] == 2 * 0x8369, "wrong BitCast specialization")
            else:
                require(arg == child and (event.event != "enter" or method.ordinary_il()), str(event))
        events[event.event].append(int(child[2:], 16))
    require(tuple(map(tuple, events.values())) == (calls, services, throws) and
            frame.outcome == ("unwind" if throws else "return"), f"{entry} incorrect chain {events}")
    return [["Entry::" + site, il, opcode, operand, entry, token],
            [label, il, "20001" if throws else "20000", callee, entry, token]]


def check_frames(frames, traces, client, sha, core):
    plan = (("Entry::" + name, item) for name in NAMES for x in INPUTS for item in roots(name, x))
    dispatch = []
    for frame, (entry, expected) in zip(frames, plan, strict=True):
        dispatch.extend(check_frame(frame, entry, expected, client, sha, core))
    sites = {tuple(r[:2]) for r in dispatch}
    require([r for r in traces if tuple(r[:2]) in sites or r[2] in ("100CA", "20000", "20001")] == dispatch,
            "missing or additional dispatch")
    print(f"PASS {len(frames)} roots, {sum(f.outcome == 'unwind' for f in frames)} exception paths")


def reject_invalid(hosts, fx, out, caller, oracle, core):
    def reject(group, libraries, names):
        values, traces, frames = capture(hosts, libraries, out, caller, group, names, oracle)
        require(not traces and not frames and all(code == 5 for _, code in values.values()),
                group + " should fail before execution")

    reject("missing-core", fx[:1], NAMES)
    reject("missing-facade", fx[1:], tuple(RANGES))
    reject("no-images", [], tuple(RANGES))
    # Host-only mutations keep the reference runtime and the original inputs intact.
    image = fx[1].read_bytes()
    methods, stride, _ = core.tables[6]
    six = core.offset(core.method("0600251E").rva)
    four = core.offset(core.method("0600251C").rva)
    require(image[four] & 3 == 2 and core.u32(six + 8) == 0x110000C0, "unexpected method headers")
    code = six + (core.u16(six) >> 12) * 4
    local = core.streams["#Blob"][0] + core.row(17, 0xC0)[0]
    changes = (
        ("helper-flags", "RangeHours", methods + (0x2552 - 1) * stride + 4, "0001", "0000"),
        ("wrong-overload", "RangeDays", four + 1 + 8, "1d250006", "1e250006"),
        ("unsigned-local", "Endpoints", local, "0307010a", "0307010b"),
        ("wrong-throw", "Endpoints", code + 0x54, "60240006", "66240006"),
        ("wrong-field", "Endpoints", code + 0x5F, "ec060004", "eb060004"),
    )
    clone = out / "changed-time.dll"
    try:
        for group, name, pos, before, after in changes:
            end = pos + len(bytes.fromhex(before))
            require(image[pos:end].hex() == before, "wrong mutation site " + group)
            clone.write_bytes(image[:pos] + bytes.fromhex(after) + image[end:])
            reject(group, [fx[0], clone], (name,))
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeSpanPrecision", source.read_text(encoding="utf-8"), NAMES)
    sha = digest(caller)
    wanted = {(n, x): (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n], strict=True)}
    with closing(Image(caller, sha)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(all(values[n, x] == ((0, 0) if n == "WideDays" else wanted[n, x]) for n, x in wanted) and
                    all(oracle["WideDays"]) and sum(r[2:4] == ["100CA", "00000080"] for r in traces) == 60 and
                    not any(f.row[7] == "System.TimeSpan::.ctor" for f in frames), "unexpected baseline")

        def positive(group, order):
            values, traces, frames = capture(hosts, order, out, caller, group, NAMES, oracle)
            require(values == wanted, group + " incorrect result")
            check_frames(frames, traces, client, sha, core)
            return traces, frames

        first = positive("forward", fx)
        reject_invalid(hosts, fx, out, caller, oracle, core)
        require(digest(caller) == sha and all(digest(p) == IMAGES[p.name] for p in fx), "modified original")
        require(positive("reverse", fx[::-1]) == first, "changed dispatch after rejection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeSpanPrecision.cs"))
    verify(**vars(parser.parse_args()))
