"""Compare TimeSpan scale and ratio IL against the .NET 10.0.14 x64 C# 14 oracle.

python -B tests/compat/bcl_audit/time_span_scale.py --hosts HOSTS --runtime FX --out NEW
Supply --baseline OLD for the prior dispatch comparison and --source CS for an external fixture.
Requires Python 3.11+, SDK 10.0.403, matching x64 plain and audit hosts. A nonzero exit
indicates a build, oracle, execution, event or rejection mismatch.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from round_graph import Graph
from time_span_operators import member
from joint_pe import Image


# RIDs below apply only to the verified CoreLib. Every public MemberRef is
# checked independently against its exact return and argument type identity.
MUL, LEFT, DIV, RATIO = 0x2572, 0x2573, 0x2574, 0x2575
PRODUCT, SPLIT, FRACTION = 0x254E, 0x254F, 0x2550
FROM, TICKS, CTOR = 0x2551, 0x251F, 0x251A
ROUND, INTERVAL, NAN = 0x0685, 0x2547, 0x120D
STRING_EQUAL = 0x0989
CASES = {
    "Right": MUL, "Left": LEFT, "Divide": DIV, "Multiply": PRODUCT, "Split": SPLIT,
    "HalfStep": PRODUCT, "Large": MUL, "Ratio": FRACTION, "Fraction": FRACTION, "InfiniteDivisor": SPLIT,
    "InvalidFactor": PRODUCT, "InvalidDivisor": DIV, "ZeroDivisor": DIV,
    "Outside": LEFT, "TinyDivisor": SPLIT,
}
NAMES = tuple(CASES)


def token(rid):
    return f"06{rid:06X}"


def expected(core):
    for name, root in CASES.items():
        graph = Graph("Entry::" + name, "Math")

        def call(parent, offset, child, body=(), unwind=False):
            label = core.method(token(child)).full_name.removeprefix("System.")
            return graph.call(token(parent), offset, token(child), label, body, throws=unwind)

        def throwing(helper, resource, ctor):
            body = call(helper, 0, resource, call(resource, 5, 0x1F56, None))
            if helper == 0x2469:
                body += call(helper, 6, 0x24BD)
            site = 11 if helper == 0x2469 else 5
            body += call(helper, site, ctor, None)
            label = core.method(token(helper)).full_name
            return body + [[graph.entry, CORE, token(helper), f"IL_{site + 5:04X}", "00000000",
                            CORE, token(helper), label, "throw"]]

        def scale(rid, x, recovery=False):
            op = {PRODUCT: MUL, LEFT: MUL, SPLIT: DIV}.get(rid, rid)
            body = call(op, 1, NAN)
            bad = not recovery and name in ("InvalidFactor", "InvalidDivisor")
            overflow = not recovery and (name in ("ZeroDivisor", "Outside") or (name == "TinyDivisor" and x))
            if bad:
                body += call(op, 10, 0x2469, throwing(0x2469, 0x1F84, 0x0C8A), True)
            else:
                # The unary Round body skips the CopySign pair at magnitude >= 2^52.
                # 0 / 0 is unordered, so it still takes the arithmetic branch.
                unordered = name == "ZeroDivisor" and not x
                large = (overflow and not unordered) or (name == "Large" and x)
                rounded = graph.nearest(0x4330000000000000 if large else 0)
                body += call(op, 17, TICKS) + call(op, 25, ROUND, rounded)
                interval = call(INTERVAL, 25, NAN) if not overflow or unordered else []
                if overflow:
                    interval += call(INTERVAL, 32, 0x2466, throwing(0x2466, 0x22EE, 0x1C30), True)
                elif name != "Large" or x != 2147483647:
                    interval += call(INTERVAL, 0x39, CTOR)
                body += call(op, 30, INTERVAL, interval, bool(overflow))
            failed = bool(bad or overflow)
            if op != rid:
                body = call(rid, 2 if rid == LEFT else 7, op, body, failed)
            return name, rid, "unwind" if failed else "return", body

        for x in INPUTS:
            yield name, FROM, "return", call(FROM, 1, CTOR)
            if root == FRACTION:
                yield name, FROM, "return", call(FROM, 1, CTOR)
                yield name, root, "return", call(root, 7, RATIO, call(RATIO, 2, TICKS) + call(RATIO, 10, TICKS))
                continue
            result = scale(root, x)
            yield result
            if name in ("InvalidFactor", "InvalidDivisor"):
                # The catch block verifies the exact ExceptionArgument name.
                yield name, STRING_EQUAL, "return", call(STRING_EQUAL, 2, 0x0987)
                continue
            if name == "ZeroDivisor":
                yield scale(SPLIT, x, True)
            elif result[2] == "unwind":
                continue
            yield name, TICKS, "return", []


def check_frames(frames, traces, client, sha, core):
    entries = []
    rounds = throws = 0
    for frame, (name, rid, outcome, body) in zip(frames, expected(core), strict=True):
        entry, source, method, site, operand, image, target, label = frame.row
        definition = core.method(target)
        owner = "System.String" if rid == STRING_EQUAL else "System.TimeSpan"
        require(entry == "Entry::" + name == client.method(method).full_name and source == sha and
                image == CORE and target == token(rid) and definition.owner == owner and
                label == definition.full_name and definition.ordinary_il() and frame.outcome == outcome,
                str(frame.row))
        if rid == STRING_EQUAL:
            require(client.reference(operand) == ("op_Equality", "0002020e0e", ""), "wrong string comparison")
        else:
            member(client, operand, definition)
        require(client.site(method, site, operand)[0][:2] == "28", "expected direct call")
        entries.append([entry, site, "28", operand, entry, method])
        events = [[*e.row, e.event] for e in frame.events()][1:-1]
        for actual, wanted in zip(events, body, strict=True):
            require(actual == wanted, f"{entry} expected {wanted} got {actual}")
            if actual[-1] == "throw":
                require(core.method(actual[2]).code[int(actual[3][3:], 16)] == 0x7A, "expected throw opcode")
            elif actual[-1] in ("enter", "service"):
                core.site(actual[2], actual[3], actual[4])
            if actual[-1] == "enter":
                require(core.method(actual[6]).ordinary_il(), "expected managed dependency")
                rounds += actual[6] == token(ROUND)
        throws += outcome == "unwind"
    sites = {(row[0], row[1]) for row in entries}
    require([r for r in traces if tuple(r[:2]) in sites] == entries and
            not any(r[2] == "100CA" for r in traces), "missing call or native fallback")
    print(f"PASS {len(entries)} roots, {rounds} Round calls, {throws} exception paths")


def check_baseline(hosts, fx, out, caller, oracle, core):
    values, traces, frames = capture(hosts, fx, out, caller, "before", NAMES, oracle)
    require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
            "unexpected baseline result")
    native = {MUL: "A3", LEFT: "A4", DIV: "A5", PRODUCT: "A3", SPLIT: "A5", FRACTION: "A6"}
    want = [("Entry::" + n, "000000" + native[rid]) for n, rid, _, _ in expected(core) if rid in native]
    require([(t[0], t[3]) for t in traces if t[2] == "100CA"] == want and
            all(f.row[6] in {token(FROM), token(TICKS), token(STRING_EQUAL)} for f in frames),
            "unexpected native route")
    print(f"PASS {len(want)} native baseline calls")


def reject_invalid(hosts, fx, out, caller, oracle, core, client):
    def reject(group, images, app, names, status, diagnostic):
        values, traces, frames = capture(hosts, images, out, app, group, names, oracle)
        require(not traces and not frames and all(code == status for _, code in values.values()),
                f"{group} must fail before execution, got {values}")
        log = (out / (group + ".priority_plain.log")).read_text(encoding="utf-8")
        require(log.count(diagnostic) == len(values), f"{group} wrong diagnostic")
        print(f"PASS {group} rejected {len(values)} rows before dispatch, status={status}")

    reject("without-core", fx[:1], caller, NAMES, 5, "assembly: missing identity")
    original = fx[1].read_bytes()
    body = core.method(token(MUL)).code
    require(original.count(body) == 1 and body[15:22] == bytes.fromhex("0f00281f250006") and
            body[25:30] == bytes.fromhex("2885060006"), "unexpected multiply body")
    start = original.index(body)
    # ldarga.s must never borrow the Double slot. A call to Round(Double,Int32)
    # cannot consume the unary operand. Neither variant can use old native math.
    tests = (
        ("borrow-double", 16, bytes((1,)), 5, "unsupported external argument address"),
        ("wrong-round", 26, bytes.fromhex("86060006"), 3, "0x06002572 IL_0019: operand type mismatch"),
    )
    clone = out / "invalid-scale.dll"
    try:
        for group, offset, data, expected_status, diagnostic in tests:
            pos = start + offset
            clone.write_bytes(original[:pos] + data + original[pos + len(data):])
            reject(group, [fx[0], clone], caller, ("Right", "Left", "Multiply"), expected_status, diagnostic)

        # Keep the value tag but substitute another real TypeRef. The public
        # binder must resolve the named operand even when its stack shape fits.
        refs = {client.string(client.row(1, i)[1]): (i << 2) | 1 for i in range(1, client.counts[1] + 1)}
        span, wrong = refs["TimeSpan"], refs["Int32"]
        require(span < 128 and wrong < 128, "expected short fixture tokens")
        sig = bytes((0, 2, 0x11, span, 0x11, span, 13))
        changed = set()
        bad = bytearray(caller.read_bytes())
        for i in range(1, client.counts[10] + 1):
            _, name, index = client.row(10, i)
            label = client.string(name)
            if label in ("op_Multiply", "op_Division") and client.blob(index) == sig:
                bad[client.streams["#Blob"][0] + index + 1 + 5] = wrong
                changed.add(label)
        require(changed == {"op_Multiply", "op_Division"}, "missing scale MemberRef")
        clone.write_bytes(bad)
        reject("wrong-operand", fx, clone, ("Right", "Divide"), 5, "missing managed method signature")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeSpanScale", source.read_text(encoding="utf-8"), NAMES)
    sha = digest(caller)
    with closing(Image(caller, sha)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            check_baseline(baseline, fx, out, caller, oracle, core)
        for group, order in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, order, out, caller, group, NAMES, oracle)
            for name in NAMES:
                for x, want in zip(INPUTS, oracle[name], strict=True):
                    require(values[name, x] == (want, 0), f"{group} {name} {x} got {values[name, x]}")
            check_frames(frames, traces, client, sha, core)
        reject_invalid(hosts, fx, out, caller, oracle, core, client)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeSpanScale.cs"))
    verify(**vars(parser.parse_args()))
