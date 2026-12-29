"""Audit CoreLib ScaleB at both exponent limits and across gradual underflow.

Run with --hosts DIR --runtime FX --out NEW. --replay DIR reuses a previous
caller and its two .NET 10.0.14 reference runs.
"""

import argparse
from pathlib import Path

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from math_cases import choose
from migration import require
from round_graph import Graph, bitcast
from round_unary import observations, prepare
from scalar_cases import framework


ROOTS = {"Math": "06000694", "MathF": "060006C9", "Double": "06001274", "Single": "06001DFC"}


def vectors(width):
    # These are input words. The reference runtime supplies every expected bit.
    bias, fraction = (127, 23) if width == 32 else (1023, 52)
    high, low = 2147483647, -2147483648
    sign = 1 << (width - 1)
    normal = 1 << fraction
    one = bias << fraction
    inf = ((bias << 1) | 1) << fraction
    tiny = 1 - bias - fraction
    quiet = inf | (normal >> 1) | 0x12345
    signal = sign | inf | 0x54321
    return [
        (0, high), (sign, low), (sign, high), (inf, low), (sign | inf, high),
        (quiet, 0), (signal, 0), (quiet | sign, high), (signal, low), (signal ^ sign, bias + 1),
        (one, bias), (one, bias + 1), (one | sign, bias + 1), (inf - 1, 1), (inf - 1, -1),
        (one, 1 - bias), (one, -bias), (one, tiny), (one, tiny - 1), (one | sign, tiny - 1),
        (one - 1, tiny - 1), (one + 1, tiny - 1), (normal - 1, 1), (normal, -1), (normal + 1, -1),
        (1, -1), (3, -1), (5, -1), (1 | sign, -1), (3 | sign, -1),
        (1, -tiny), (1, bias * 2), (1, bias * 2 + 1), (1, high), (1 | sign, high),
        (inf - 1, -bias * 2), (inf - 1, tiny - bias), (sign | (inf - 1), low), (one, low), (one, high),
    ]


def methods():
    for owner in ROOTS:
        single = owner in ("MathF", "Single")
        width, kind, cast = (32, "Single", "int") if single else (64, "Double", "long")
        pairs = vectors(width)
        for start in range(0, len(pairs), len(INPUTS)):
            group = pairs[start:start + len(INPUTS)]
            raw = choose([f"unchecked(({cast})0x{word:X}UL)" for word, _ in group])
            scale = choose([str(exponent) for _, exponent in group])
            source = f"BitConverter.Int{width}BitsTo{kind}({raw})"
            result = f"BitConverter.{kind}ToInt{width}Bits({owner}.ScaleB(value, exponent))"
            for word in ("Lo",) if single else ("Lo", "Hi"):
                name = f"{owner}_{start}_{word}"
                expr = result if word == "Lo" else f"((ulong){result} >> 32)"
                yield name, (owner, True), (
                    f"public static int {name}(int x) {{ var value = {source}; int exponent = {scale}; "
                    f"return unchecked((int){expr}); }}"
                )
        name = owner + "_Only"
        value = "0.75f" if single else "0.75"
        yield name, (owner, False), f"public static int {name}(int x) => (int){owner}.ScaleB({value}, x % 5);"


def children(graph):
    root = ROOTS[graph.math]
    token, cast = ("06000D4C", "2B000238") if graph.single else ("06000D4A", "2B000236")
    label = f"BitConverter::Int{graph.width}BitsTo{graph.kind}"
    body = graph.call(root, 0x69 if graph.single else 0xA1, token, label, [bitcast(graph.entry, token, cast)])
    if graph.owner == graph.kind:
        return graph.call(ROOTS[graph.kind], 2, root, graph.math + "::ScaleB", body)
    return body


def audit(caller, spec, sites, dispatch, trace):
    app = digest(caller)
    calls, expected = [], []
    for name, (owner, raw), _ in spec:
        entry = "Entry::" + name
        graph = Graph(entry, owner)
        tag = "0C" if graph.single else "0D"
        root = ROOTS[owner]
        operands = [(root, f"System.{owner}::ScaleB", "0002" + tag * 2 + "08")]
        if raw:
            operands.insert(0, ("06000D4C", "System.BitConverter::Int32BitsToSingle", "00010C08") if graph.single
                            else ("06000D4A", "System.BitConverter::Int64BitsToDouble", "00010D0A"))
            operands.append(("06000D4B", "System.BitConverter::SingleToInt32Bits", "0001080C") if graph.single
                            else ("06000D49", "System.BitConverter::DoubleToInt64Bits", "00010A0D"))
        require([tuple(x[3:]) for x in sites[name]] == operands, "wrong original calls in " + name)
        for _ in INPUTS:
            for i, (method, at, member, target, label, _) in enumerate(sites[name]):
                calls.append([entry, at, "28", member, entry, method])
                if raw and not i:
                    calls.append([entry, at, "100A3", "0000003C" if graph.single else "0000003D", entry, method])
                else:
                    calls.append([label, at, "20000", target, entry, method])
                    frame = [entry, app, method, at, member, CORE, target, label]
                    body = children(graph) if target == root else [
                        bitcast(entry, target, "2B000237" if graph.single else "2B000235")
                    ]
                    expected.extend([frame + ["enter"], *body, frame + ["return"]])
    require(calls == dispatch, "unexpected entry dispatch")
    actual = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    require(expected == actual, "unexpected or missing CoreLib call")
    return len(calls), len(expected)


def run(hosts, runtime, out, replay=None):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec)
    rows, sites = observations(caller, spec, 52)
    print("RoundCases", digest(caller), "CoreLib", CORE)
    for label, dependencies in (("linked", images), ("partial", images[:1]), ("bare", [])):
        selected = spec if label == "linked" else [item for item in spec if not item[1][1]]
        wanted = {name: rows[name] for name, _, _ in selected}
        actual, dispatch, trace = invoke(hosts, out, label, dependencies, caller, wanted)
        for name, values in wanted.items():
            correct = answers(name, values, "reject") if label != "linked" else [(v, 0) for v in values]
            require([actual[name, x] for x in INPUTS] == correct, f"wrong {label} result at {name}")
        if label != "linked":
            require(not dispatch and not trace.read_bytes(), "incomplete registry executed calls")
            print(label, len(actual), "rejected")
        else:
            calls, events = audit(caller, selected, sites, dispatch, trace)
            print(label, len(actual), "rows", calls, "dispatch", events, "managed events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
