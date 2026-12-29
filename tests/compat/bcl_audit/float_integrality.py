"""Check the original .NET 10.0.14 integer and parity predicates on IEEE values.

Use --hosts DIR --runtime FX --out NEW. Add --replay DIR to reuse both oracle runs.
"""

import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from binary_exponent import WIDTHS
from decimal_cases import CORE, INPUTS, answers, digest, invoke
from math_cases import choose
from migration import require
from round_graph import Graph
from round_unary import observations, prepare
from scalar_cases import framework
from unsigned_log2 import reject


NAMES = ("IsInteger", "IsOddInteger", "IsEvenInteger")
TARGETS = {
    64: ("0600129C", "0600129D", "0600129A"),
    32: ("06001E24", "06001E25", "06001E22"),
    16: ("06001528", "06001529", "06001526"),
}


def words(width):
    # The final groups straddle the last exactly representable odd integer.
    _, _, _, bias, fraction = WIDTHS[width]
    sign = 1 << (width - 1)
    normal = 1 << fraction
    one, two, three = bias << fraction, (bias + 1) << fraction, (bias + 1) << fraction | normal >> 1
    limit = (bias + fraction + 1) << fraction
    inf = ((bias << 1) | 1) << fraction
    return [
        0, sign, 1, sign | 1, normal - 1,
        normal, one - 1, one, one + 1, sign | one,
        two, sign | two, three, sign | three, one | (normal >> 1),
        limit - 2, limit - 1, sign | (limit - 1), limit, limit + 1,
        inf - 1, sign | (inf - 1), inf, inf | sign, inf | 0x25,
        sign | inf | (normal >> 1) | 0x15, sign | (one + 1), two - 1, two + 1, sign | (limit + 1),
    ]


def methods():
    for width in TARGETS:
        owner, cast, word, *_ = WIDTHS[width]
        bits = words(width)
        for op in NAMES:
            for start in range(0, len(bits), len(INPUTS)):
                group = bits[start:start + len(INPUTS)]
                raw = choose([f"unchecked(({cast})0x{value:X}UL)" for value in group])
                arg = f"BitConverter.{word}BitsTo{owner}(({cast})({raw}))"
                name = f"{owner}_{op}_{start}"
                yield name, (width, op, group), f"public static int {name}(int x) => {owner}.{op}({arg}) ? 1 : 0;"
            if width != 16:
                name = f"{owner}_{op}_Only"
                yield name, (width, op, None), f"public static int {name}(int x) => {owner}.{op}(x) ? 1 : 0;"


# The TypeRef coded index for Half is local to this generated caller.
ARGUMENTS = {
    64: ("0D", "06000D4A", "00010D0A", "0000003D"),
    32: ("0C", "06000D4C", "00010C08", "0000003C"),
    16: ("1145", "06000D54", "0001114507", "0000003E"),
}


def widening(graph, parent):
    # Half.op_Explicit(Half) reconstructs a Single from its raw fields.
    cast = "060014CA"
    body = graph.call(cast, 1, "06000D4D", "BitConverter::HalfToInt16Bits")
    for offset in (0x45, 0x4B, 0x51, 0x58):
        body += graph.bits(cast, offset, reverse=offset != 0x51)
    return graph.call(parent, 1, cast, "Half::op_Explicit", body)


def real_body(graph, op, finite, integral):
    integer = TARGETS[graph.width][0]
    root = TARGETS[graph.width][NAMES.index(op)]
    prefix = graph.kind + "::"
    absolute = "06001E1C" if graph.single else "06001294"
    if graph.single and op == "IsEvenInteger":
        # This body uses the absolute Single bit pattern directly.
        body = graph.call(root, 1, absolute, prefix + "Abs", graph.magnitude(absolute, 1))
        return body + graph.bits(root, 6)
    check = "06001D93" if graph.single else "0600120B"
    body = graph.call(integer, 1, check, prefix + "IsFinite", graph.bits(check, 1))
    if finite:
        wrapper = "06001DE1" if graph.single else "06001259"
        math = graph.call(wrapper, 1, graph.truncate, graph.math + "::Truncate", graph.split())
        body += graph.call(integer, 10, wrapper, prefix + "Truncate", math)
    if op != "IsInteger":
        body = graph.call(root, 1, integer, prefix + "IsInteger", body)
        if integral:
            body += graph.call(root, 15 if graph.single else 19, absolute, prefix + "Abs",
                               graph.magnitude(absolute, 1))
    return body


def children(entry, width, op, raw, integral):
    # The companion IsInteger oracle row selects the branch after the nested call.
    _, _, _, bias, fraction = WIDTHS[width]
    mask = (bias << 1) | 1
    finite = (raw >> fraction) & mask != mask
    graph = Graph(entry, "Double" if width == 64 else "Single")
    body = real_body(graph, op, finite, integral)
    if width != 16:
        return body
    index = NAMES.index(op)
    root = TARGETS[16][index]
    return widening(graph, root) + graph.call(root, 7, TARGETS[32][index], "Single::" + op, body)


def audit(caller, spec, sites, rows, dispatch, trace, bare=False):
    app = digest(caller)
    calls, expected = [], []
    for name, (width, op, raw), _ in spec:
        entry = "Entry::" + name
        owner, _, word, *_ = WIDTHS[width]
        root = TARGETS[width][NAMES.index(op)]
        tag, converter, sig, builtin = ARGUMENTS[width]
        operands = [(root, f"System.{owner}::{op}", "000102" + tag)]
        if raw:
            operands.insert(0, (converter, f"System.BitConverter::{word}BitsTo{owner}", sig))
        require([tuple(x[3:]) for x in sites[name]] == operands, "wrong original calls in " + name)
        if bare and width == 32 and op == "IsEvenInteger":
            continue  # Already required a registered implementation before this migration.
        for i in range(len(INPUTS)):
            for method, at, member, target, label, _ in sites[name]:
                calls.append([entry, at, "28", member, entry, method])
                if target == converter:
                    calls.append([entry, at, "100A3", builtin, entry, method])
                elif bare:
                    code = {"IsInteger": "3A", "IsOddInteger": "3C", "IsEvenInteger": "3B"}[op]
                    calls.append([entry, at, "100E5", "0000" + code + tag, entry, method])
                else:
                    calls.append([label, at, "20000", target, entry, method])
                    frame = [entry, app, method, at, member, CORE, target, label]
                    # All directly converted Int32 arguments are finite.
                    integral = rows[name.replace(op, "IsInteger")][i]
                    body = children(entry, width, op, raw[i] if raw else 0, integral)
                    expected.extend([frame + ["enter"], *body, frame + ["return"]])
    require(calls == dispatch, "unexpected entry dispatch")
    actual = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    if actual != expected:
        index = next((i for i, pair in enumerate(zip(actual, expected)) if pair[0] != pair[1]),
                     min(len(actual), len(expected)))
        raise ValueError(f"wrong event {index}, got {actual[index:index+1]}, expected {expected[index:index+1]}")
    return len(calls), len(expected)


def guards(hosts, out, caller, images, rows):
    # Only NovaCLR sees these private copies of the registered implementation.
    facade, core = images
    original = core.read_bytes()
    for label, sequence, index, data, names in (
            ("cross-width", "0228CA1400066B28241E00062A", 8, "9C12", ("Half_IsInteger_0",)),
            ("unsigned-rem", "22000000405D281C1E0006", 5, "5E",
             ("Single_IsOddInteger_0", "Half_IsOddInteger_0")),
            ("bad-argument", "02280B1200062C0A02022859120006", 8, "03",
             ("Double_IsInteger_Only", "Double_IsEvenInteger_Only", "Double_IsOddInteger_Only")),
            ("wrong-truncate", "0228931D00062C0A020228E11D0006", 11, "5912",
             ("Single_IsInteger_Only", "Single_IsOddInteger_Only", "Half_IsInteger_0"))):
        source, value = bytes.fromhex(sequence), bytes.fromhex(data)
        replacement = source[:index] + value + source[index + len(value):]
        require(original.count(source) == 1 and len(source) == len(replacement), label + " source drift")
        with TemporaryDirectory(dir=out) as folder:
            variant = Path(folder) / core.name
            variant.write_bytes(original.replace(source, replacement))
            reject(hosts, out, label, caller, [facade, variant], {n: rows[n] for n in names}, 3)
    require(digest(core) == CORE, "changed platform image")
    print("PASS 45 pre-execution rejections across four altered CoreLib images")


def run(hosts, runtime, out, replay=None):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec)
    rows, sites = observations(caller, spec, 60)
    print("RoundCases", digest(caller), "CoreLib", CORE)
    for label, dependencies in (("linked", images), ("partial", images[:1]), ("bare", [])):
        selected = spec if label != "bare" else [item for item in spec if item[1][2] is None]
        wanted = {name: rows[name] for name, _, _ in selected}
        actual, dispatch, trace = invoke(hosts, out, label, dependencies, caller, wanted)
        for name, values in wanted.items():
            blocked = label == "partial" or (label == "bare" and name == "Single_IsEvenInteger_Only")
            correct = answers(name, values, "reject") if blocked else [(v, 0) for v in values]
            require([actual[name, x] for x in INPUTS] == correct, f"wrong {label} result at {name}")
        if label == "partial":
            require(not dispatch and not trace.read_bytes(), "incomplete registry executed calls")
            print(label, len(actual), "rejected")
        else:
            calls, events = audit(caller, selected, sites, rows, dispatch, trace, label == "bare")
            print(label, len(actual), "rows", calls, "dispatch", events, "managed events")
    guards(hosts, out, caller, images, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
