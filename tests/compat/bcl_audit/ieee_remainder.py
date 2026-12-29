"""Check the four .NET 10.0.14 IEEE remainder entries and their original Round calls.

Run with --hosts DIR --runtime FX --out NEW. Use --replay DIR for a recorded caller.
"""

import argparse
from pathlib import Path
import struct

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from math_cases import choose
from migration import require
from round_graph import Graph, TARGETS, bitcast
from round_unary import observations, prepare
from scalar_cases import framework


ROOTS = {"Math": "06000660", "MathF": "060006BA", "Double": "0600126F", "Single": "06001DF7"}


def vectors(width):
    # The labels describe reachable IL branches, never the expected return bits.
    # Construct operands as raw words so a signaling NaN survives the caller.
    single = width == 32
    sign = 1 << (width - 1)
    inf = 0x7F800000 if single else 0x7FF0000000000000
    quiet = 0x7FC12345 if single else 0x7FF8123456789ABC
    signal = 0xFFA54321 if single else 0xFFF0000000000BAD

    def raw(value):
        return int.from_bytes(struct.pack("<f" if single else "<d", value), "little")

    one, two = raw(1), raw(2)
    return [
        (raw(x), raw(y), "tie") for x, y in ((1, 2), (3, 2), (5, -2), (-7, 2), (-9, -2))
    ] + [
        (0, two, "zero_tie"), (sign, two, "negative"), (raw(-4), two, "negative"),
        (raw(4), raw(-2), "zero"), (sign, inf, "negative"),
        (one, 0, "invalid"), (raw(-1), sign, "invalid"), (inf, two, "invalid"),
        (inf | sign, two, "invalid"), (0, 0, "invalid"),
        (quiet, one, "first"), (signal, quiet, "first"), (one, signal, "second"),
        (quiet, signal, "first"), (inf, quiet, "second"),
        (one - 1, two, "normal"), (one + 1, two, "normal"), (1, two, "normal"),
        (3, 2, "tie"), (inf - 1, two, "zero"),
        (raw(5), raw(3), "normal"), (raw(-5), raw(-3), "normal"), (raw(-1), inf, "normal"),
        (sign | 1, 1, "negative"), (inf - 1, inf | sign, "normal"),
    ]


def methods():
    for owner in ROOTS:
        api = "IEEERemainder" if owner in ("Math", "MathF") else "Ieee754Remainder"
        width = TARGETS[owner][0]
        kind, cast = ("Single", "int") if width == 32 else ("Double", "long")
        pairs = vectors(width)
        for start in range(0, len(pairs), len(INPUTS)):
            group = pairs[start:start + len(INPUTS)]
            args = []
            for slot in (0, 1):
                raw = choose([f"unchecked(({cast})0x{pair[slot]:X}UL)" for pair in group])
                args.append(f"BitConverter.Int{width}BitsTo{kind}({raw})")
            result = f"BitConverter.{kind}ToInt{width}Bits({owner}.{api}(left, right))"
            for word in ("Lo", "Hi") if width == 64 else ("Lo",):
                name = f"{owner}_{start}_{word}"
                expr = result if word == "Lo" else f"((ulong){result} >> 32)"
                yield name, (owner, api, group), (
                    f"public static int {name}(int x) {{ var left = {args[0]}; var right = {args[1]}; "
                    f"return unchecked((int){expr}); }}"
                )
        name = owner + "_Only"
        yield name, (owner, api, None), (
            f"public static int {name}(int x) => (int){owner}.{api}((x % 7) + 12, 7);"
        )


def children(graph, branch):
    single = graph.single
    root = ROOTS[graph.math]
    check = "06001D95" if single else "0600120D"
    events = []
    for offset, end in ((1, "first"), (0x0B, "second"), (0x19, "invalid")):
        events += graph.call(root, offset, check, graph.kind + "::IsNaN")
        if branch == end:
            return events

    if branch in ("negative", "zero", "zero_tie"):
        test = "06001D97" if single else "0600120F"
        method, spec = ("06000D4B", "2B000237") if single else ("06000D49", "2B000235")
        bits = graph.call(test, 1, method, f"BitConverter::{graph.kind}ToInt{graph.width}Bits",
                          [bitcast(graph.entry, method, spec)])
        events += graph.call(root, 0x2F if single else 0x37, test, graph.kind + "::IsNegative", bits)
        if branch == "negative":
            return events

    # Equal absolute values visit Round. Other finite paths compare both
    # magnitudes again. Positive zero also reaches Round because Sign(0)
    # is zero. All test quotients in this branch are small.
    shift = 0 if single else 12
    events += graph.magnitude(root, 0x3E + shift)
    if single:
        nested = graph.call("060006C7", 1, "06000690", "Math::Sign")
        events += graph.call(root, 0x44, "060006C7", "MathF::Sign", nested)
    else:
        events += graph.call(root, 0x50, "0600068A", "Math::Sign")
    for offset in (0x4E, 0x54):
        events += graph.magnitude(root, offset + shift)
    tie = branch in ("tie", "zero_tie")
    if tie:
        events += graph.call(root, 0x60 + shift, graph.unary, graph.math + "::Round", graph.nearest(0))
    for offset in ((0x65, 0x6B) if tie else (0x77, 0x7D)):
        events += graph.magnitude(root, offset + shift)
    return events


def audit(caller, spec, sites, dispatch, trace, bare=False):
    app = digest(caller)
    calls, expected = [], []
    for name, (owner, api, group), _ in spec:
        entry = "Entry::" + name
        graph = Graph(entry, owner)
        tag = "0C" if graph.single else "0D"
        operands = [(ROOTS[owner], f"System.{owner}::{api}", "0002" + tag * 3)]
        if group:
            load = (("06000D4C", "System.BitConverter::Int32BitsToSingle", "00010C08") if graph.single
                    else ("06000D4A", "System.BitConverter::Int64BitsToDouble", "00010D0A"))
            store = (("06000D4B", "System.BitConverter::SingleToInt32Bits", "0001080C") if graph.single
                     else ("06000D49", "System.BitConverter::DoubleToInt64Bits", "00010A0D"))
            operands = [load, load, *operands, store]
        require([tuple(x[3:]) for x in sites[name]] == operands, "wrong original calls in " + name)
        for index in range(len(INPUTS)):
            for i, (method, at, member, target, label, _) in enumerate(sites[name]):
                calls.append([entry, at, "28", member, entry, method])
                if group and i < 2:
                    calls.append([entry, at, "100A3", "0000003C" if graph.single else "0000003D", entry, method])
                elif bare:
                    calls.append([entry, at, "100E5", "00001B" + tag, entry, method])
                else:
                    calls.append([label, at, "20000", target, entry, method])
                    frame = [entry, app, method, at, member, CORE, target, label]
                    if target == ROOTS[owner]:
                        body = children(graph, group[index][2] if group else "normal")
                        if owner == graph.kind:
                            body = graph.call(target, 2, ROOTS[graph.math], graph.math + "::IEEERemainder", body)
                    else:
                        body = [bitcast(entry, target, "2B000237" if graph.single else "2B000235")]
                    expected.extend([frame + ["enter"], *body, frame + ["return"]])
    require(calls == dispatch, "unexpected entry dispatch")
    actual = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    require(expected == actual, "unexpected or missing CoreLib call")
    return len(calls), len(expected)


def run(hosts, runtime, out, replay=None):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec)
    rows, sites = observations(caller, spec, 40)
    print("RoundCases", digest(caller), "CoreLib", CORE)
    for label, dependencies in (("linked", images), ("partial", images[:1]), ("bare", [])):
        selected = spec if label == "linked" else [item for item in spec if item[1][2] is None]
        wanted = {name: rows[name] for name, _, _ in selected}
        actual, dispatch, trace = invoke(hosts, out, label, dependencies, caller, wanted)
        for name, values in wanted.items():
            correct = answers(name, values, "reject") if label == "partial" else [(v, 0) for v in values]
            require([actual[name, x] for x in INPUTS] == correct, f"wrong {label} result at {name}")
        if label == "partial":
            require(not dispatch and not trace.read_bytes(), "incomplete registry executed calls")
            print(label, len(actual), "rejected")
        else:
            calls, events = audit(caller, selected, sites, dispatch, trace, label == "bare")
            print(label, len(actual), "rows", calls, "dispatch", events, "managed events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
