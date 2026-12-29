"""Verify .NET 10.0.14 ILogB bodies, exponent readers and the software subnormal path.

Run with --hosts DIR --runtime FX --out NEW. --replay DIR reuses both reference runs.
"""

import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from math_cases import choose
from migration import require
from round_graph import Graph
from round_unary import observations, prepare
from scalar_cases import framework
from unsigned_log2 import reject, trace as leading_trace


ROOTS = {
    "Math": (64, "06000661"), "Double": (64, "06001270"),
    "MathF": (32, "060006BB"), "Single": (32, "06001DF8"),
    "Half": (16, "060014FE"),
}
WIDTHS = {
    64: ("Double", "long", "Int64", 1023, 52),
    32: ("Single", "int", "Int32", 127, 23),
    16: ("Half", "ushort", "UInt16", 15, 10),
}


def words(width):
    # Include both sides of the UInt64 LeadingZeroCount high-word test.
    _, _, _, bias, fraction = WIDTHS[width]
    sign = 1 << (width - 1)
    normal = 1 << fraction
    one = bias << fraction
    inf = ((bias << 1) | 1) << fraction
    middle = 1 << (32 if width == 64 else fraction // 2)
    quiet = inf | (normal >> 1) | 0x15
    signal = inf | 0x2B
    return [
        0, sign, inf, inf | sign, quiet,
        signal, signal | sign, quiet | sign, inf - 1, sign | (inf - 1),
        1, sign | 1, 2, 3, sign | 3,
        middle - 1, middle, middle + 1, normal - 1, sign | (normal - 1),
        normal, normal + 1, sign | normal, one - 1, one,
        one + 1, one | sign, one + normal, inf - normal, inf - normal - 1,
    ]


def methods():
    for owner, (width, _) in ROOTS.items():
        kind, cast, word, *_ = WIDTHS[width]
        bits = words(width)
        for start in range(0, len(bits), len(INPUTS)):
            group = bits[start:start + len(INPUTS)]
            raw = choose([f"unchecked(({cast})0x{value:X}UL)" for value in group])
            arg = f"BitConverter.{word}BitsTo{kind}(({cast})({raw}))"
            name = f"{owner}_{start}"
            yield name, (owner, group), f"public static int {name}(int x) => {owner}.ILogB({arg});"
        if width != 16:
            name = owner + "_Only"
            yield name, (owner, None), f"public static int {name}(int x) => {owner}.ILogB(x);"


# IsNormal, IsZero, IsFinite, Abs, get_Exponent, get_BiasedExponent,
# get_TrailingSignificand and both Extract...FromBits methods.
HELPERS = {
    64: ("06001211", "06001214", "0600120B", "06001294", "06001206", "06001205",
         "06001208", "06001209", "0600120A"),
    32: ("06001D99", "06001D9C", "06001D93", "06001E1C", "06001D8E", "06001D8D",
         "06001D90", "06001D91", "06001D92"),
    16: ("06001486", "06001489", "06001480", None, "06001475", "06001474",
         "06001477", "06001478", "06001479"),
}
# Caller operand, input conversion, caller signature and existing builtin dispatch.
ARGUMENTS = {
    64: ("0D", "06000D4A", "00010D0A", "0000003D"),
    32: ("0C", "06000D4C", "00010C08", "0000003C"),
    16: ("114D", "06000D54", "0001114D07", "0000003E"),
}


class Exponent(Graph):
    def __init__(self, entry, owner):
        self.entry, self.owner = entry, owner
        self.width, self.target = ROOTS[owner]
        self.single = self.width == 32
        self.kind, _, self.word, self.bias, self.frac = WIDTHS[self.width]
        self.math = {64: "Math", 32: "MathF", 16: "Half"}[self.width]
        self.root = ROOTS[self.math][1]

    def reader(self, normal):
        exponent, biased, trailing, exp_bits, sig_bits = HELPERS[self.width][4:]
        getter, extract, label = ((biased, exp_bits, "BiasedExponent") if normal else
                                  (trailing, sig_bits, "TrailingSignificand"))
        half = self.width == 16
        body = [] if half else self.bits(getter, 2)
        body += self.call(getter, 6 if half else 7, extract, self.kind + "::Extract" + label + "FromBits")
        if normal:
            body = self.call(exponent, 1, biased, self.kind + "::get_BiasedExponent", body)
            return self.call(self.root, 0x3C if self.width == 64 else 0x38, exponent,
                             self.kind + "::get_Exponent", body)
        return self.call(self.root, 0x2B if self.width == 64 else 0x28, trailing,
                         self.kind + "::get_TrailingSignificand", body)

    def children(self, raw):
        # Only classify the branch here. Expected return values come from both oracle runs.
        normal, zero, finite, absolute = HELPERS[self.width][:4]
        prefix = self.kind + "::"
        half = self.width == 16
        check = []
        if not half:
            check = self.call(normal, 1, absolute, prefix + "Abs", self.magnitude(absolute, 1))
            check += self.bits(normal, 6)
        body = self.call(self.root, 1, normal, prefix + "IsNormal", check)
        magnitude = raw & ((1 << (self.width - 1)) - 1)
        infinity = ((self.bias << 1) | 1) << self.frac
        if (1 << self.frac) <= magnitude < infinity:
            body += self.reader(True)
        else:
            body += self.call(self.root, 9, zero, prefix + "IsZero")
            if magnitude:
                body += self.call(self.root, 0x17, finite, prefix + "IsFinite", [] if half else self.bits(finite, 1))
                if magnitude < infinity:
                    body += self.reader(False)
                    # Half also selects the UInt32 overload in the original IL.
                    wide = self.width == 64
                    width, tag, offset, token = ((64, 11, "IL_0030", "06002CF6") if wide else
                                                 (32, 9, "IL_002D", "06002CF5"))
                    frame = [self.entry, CORE, self.root, offset, token, CORE, token,
                             "System.Numerics.BitOperations::LeadingZeroCount"]
                    body += leading_trace(frame, tag, width, width - magnitude.bit_length())
        if self.target != self.root:
            return self.call(self.target, 1, self.root, self.math + "::ILogB", body)
        return body


def audit(caller, spec, sites, dispatch, trace):
    app = digest(caller)
    calls, expected = [], []
    for name, (owner, raw), _ in spec:
        entry = "Entry::" + name
        graph = Exponent(entry, owner)
        tag, converter, sig, builtin = ARGUMENTS[graph.width]
        operands = [(graph.target, f"System.{owner}::ILogB", "000108" + tag)]
        if raw:
            operands.insert(0, (converter, f"System.BitConverter::{graph.word}BitsTo{graph.kind}", sig))
        require([tuple(x[3:]) for x in sites[name]] == operands, "wrong original calls in " + name)
        for index, x in enumerate(INPUTS):
            for method, at, member, target, label, _ in sites[name]:
                calls.append([entry, at, "28", member, entry, method])
                if target == converter:
                    calls.append([entry, at, "100A3", builtin, entry, method])
                else:
                    calls.append([label, at, "20000", target, entry, method])
                    frame = [entry, app, method, at, member, CORE, target, label]
                    # The direct Int32 inputs convert to zero or a normal value.
                    bits = raw[index] if raw else int(bool(x)) << graph.frac
                    expected.extend([frame + ["enter"], *graph.children(bits), frame + ["return"]])
    require(calls == dispatch, "unexpected entry dispatch")
    actual = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    if actual != expected:
        i = next((i for i, pair in enumerate(zip(actual, expected)) if pair[0] != pair[1]),
                 min(len(actual), len(expected)))
        raise ValueError(f"wrong managed event {i}, got {actual[i:i+1]}, expected {expected[i:i+1]}")
    return len(calls), len(expected)


def guards(hosts, out, caller, images, rows):
    # Only NovaCLR sees these private copies. Keep the original image and both
    # reference runs intact and require rejection before the first dispatch.
    facade, core = images
    original = core.read_bytes()
    doubles = ("Math_Only", "Double_Only")
    singles = ("MathF_Only", "Single_Only")
    for label, sequence, index, data, names, status in (
            ("wrong-width", "024F284F0D000628091200062A", 1, "4E", doubles, 5),
            ("wrong-source", "0F00288E1D00062A", 1, "01", singles, 3),
            ("cross-owner", "0F00288E1D00062A", 3, "0612", singles, 3),
            ("direct-biased", "0F0028061200062A", 3, "05", doubles, 3),
            ("wrong-field", "027B3A05000428781400062A", 2, "39", ("Half_20",), 5)):
        source, value = bytes.fromhex(sequence), bytes.fromhex(data)
        changed = source[:index] + value + source[index + len(value):]
        require(original.count(source) == 1 and len(source) == len(changed), label + " source drift")
        with TemporaryDirectory(dir=out) as folder:
            variant = Path(folder) / core.name
            variant.write_bytes(original.replace(source, changed))
            reject(hosts, out, label, caller, [facade, variant], {n: rows[n] for n in names}, status)
    require(digest(core) == CORE, "changed platform image")
    print("PASS 45 pre-execution rejections across five altered CoreLib images")


def run(hosts, runtime, out, replay=None):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec)
    rows, sites = observations(caller, spec, 34)
    print("RoundCases", digest(caller), "CoreLib", CORE)
    for label, dependencies in (("linked", images), ("partial", images[:1]), ("bare", [])):
        actual, dispatch, trace = invoke(hosts, out, label, dependencies, caller, rows)
        for name, values in rows.items():
            correct = answers(name, values, "reject") if label != "linked" else [(v, 0) for v in values]
            require([actual[name, x] for x in INPUTS] == correct, f"wrong {label} result at {name}")
        if label != "linked":
            require(not dispatch and not trace.read_bytes(), "incomplete registry executed calls")
            print(label, len(actual), "rejected")
        else:
            calls, events = audit(caller, spec, sites, dispatch, trace)
            print(label, len(actual), "rows", calls, "dispatch", events, "managed events")
    guards(hosts, out, caller, images, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
