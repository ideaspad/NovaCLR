"""Check Half.ScaleB across typed MethodDef calls on .NET 10.0.14 win-x64.

python -B tests/compat/bcl_audit/half_scale_frames.py --hosts BIN --runtime FX --out NEW
Add --replay OLD to reuse both Microsoft reference runs and the C# 14 caller.
"""
import argparse
from contextlib import closing
from pathlib import Path
import sys

from binary_exponent import Exponent
from decimal_cases import CORE, INPUTS, answers, digest, invoke
from half_round_frames import SITES, word
from math_cases import choose
from migration import ROOT, require
from round_graph import Graph
from round_unary import observations, prepare
from scalar_cases import framework
from scale_binary import children

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
from linked_events import LinkedFrame, parse_events


# Every result, including the payload of a converted NaN, comes from the reference runs.
HIGH, LOW = 2147483647, -2147483648
CASES = (
    ((0, HIGH), (0x8000, LOW), (0x8000, HIGH), (0x7C00, LOW), (0xFC00, HIGH)),
    ((0x7C01, 0), (0xFC03, LOW), (0x7EA9, HIGH), (0xFE01, -1), (0x7D55, 1)),
    ((0x3C00, 15), (0x3C00, 16), (0xBC00, 16), (0x7BFF, 1), (0xFBFF, -1)),
    ((0x3C00, -14), (0x3C00, -15), (0x3C00, -24), (0x3C00, -25), (0xBC00, -25)),
    ((0x3BFF, -25), (0x3C01, -25), (0x3FF, 1), (0x400, -1), (0x401, -1)),
    ((1, -1), (3, -1), (5, -1), (0x8001, -1), (0x8003, -1)),
    ((1, 24), (1, 39), (1, 40), (1, HIGH), (0x8001, HIGH)),
    ((0x7BFF, -30), (0x7BFF, -39), (0xFBFF, LOW), (0x3C00, LOW), (0x3C00, HIGH)),
    ((1, 127), (1, 128), (1, 254), (1, 255), (1, 65536)),
    ((0x7BFF, -126), (0x7BFF, -127), (0x7BFF, -228), (0x7BFF, -229), (0x7BFF, -65536)),
)
NORMALIZE = {
    "NormalizeFinite": (1, 0x83FF, 0x400, 0xBA05, 0x7BFF),
    "NormalizeSpecial": (0, 0x8000, 0x7C00, 0xFC00, 0x7D85),
}
ORACLE = """
    private static int Exponent(Half value) => Half.ILogB(value);
    private static Half Round(Half value, int digits, MidpointRounding mode) =>
        Half.Round(value, digits, mode);
    private static Half Unsigned(Half value, uint exponent) => value;
""" + SITES


def methods():
    for index, group in enumerate(CASES):
        name = "Raw" + str(index)
        value = word([bits for bits, _ in group])
        exponent = choose([str(power) for _, power in group])
        yield name, "", (
            f"public static Half Apply{name}(Half value, int n) => Half.ScaleB(value, n);\n"
            f"    public static int {name}(int x) => BitConverter.HalfToUInt16Bits(Apply{name}({value}, {exponent}));"
        )
    for name, words in NORMALIZE.items():
        yield name, "", (
            f"public static Half Apply{name}(Half value, int n) => Half.ScaleB(value, n);\n"
            f"    public static int {name}(int x) {{ var value = {word(words)}; "
            f"return BitConverter.HalfToUInt16Bits(Apply{name}(value, unchecked(-Exponent(value)))); }}"
        )
    # Round the scaled Half through another user MethodDef. Preserve the full Int32
    # digit count and enum even if the low 16 bits happen to be in range.
    value = word([0x3C00, 0xC200, 0x4500, 0xC700, 0x4880])
    bad = choose(["65536", "-1", "int.MinValue", "int.MaxValue", "65538"])
    for name in ("EvenAndDirected", "BadMode", "BadBoth"):
        mode = "ChooseMode(x)" if name == "EvenAndDirected" else f"(MidpointRounding)({bad})"
        digits = bad if name == "BadBoth" else "0"
        body = f"return BitConverter.HalfToUInt16Bits(Round(Apply{name}({value}, -1), {digits}, {mode}));"
        fault = name if name.startswith("Bad") else ""
        if fault:
            body = (f"try {{ {body} }} "
                    'catch (ArgumentOutOfRangeException e) { return e.ParamName == "digits" ? e.HResult : 1; } '
                    'catch (ArgumentException e) { return e.ParamName == "mode" ? e.HResult : 2; }')
        yield name, fault, (
            f"public static Half Apply{name}(Half value, int n) => Half.ScaleB(value, n);\n"
            f"    public static int {name}(int x) {{ {body} }}"
        )
    # Positive control for the same caller and registry after a rejected MemberRef.
    yield "Control", "", (
        "public static Half ApplyControl(Half value) => Half.Truncate(value);\n"
        f"    public static int Control(int x) => BitConverter.HalfToUInt16Bits(ApplyControl({value}));"
    )


def helper(app, name):
    tokens = [rid for rid in range(1, app.counts[6] + 1) if app.string(app.row(6, rid)[3]) == name]
    require(len(tokens) == 1, "ambiguous helper " + name)
    return tokens[0]


def wrong_exponent(caller, out, member):
    # The good MemberRef and the user Apply methods can share a #Blob. Redirect
    # only that MemberRef to a uint signature and leave every MethodDef unchanged.
    different = out / "wrong-exponent" / caller.name
    different.parent.mkdir()
    with closing(Image(caller, digest(caller))) as app:
        rid = int(member[2:], 16)
        _, name, old = app.row(10, rid)
        replacement = app.row(6, helper(app, "Unsigned"))[4]
        sig = app.blob(old)
        require(app.string(name) == "ScaleB" and sig[-1] == 8 and app.blob(replacement) == sig[:-1] + b"\x09",
                "unexpected exponent signature")
        start, stride, widths = app.tables[10]
        end = start + rid * stride
        data = bytearray(app.data)
        data[end - widths[2]:end] = replacement.to_bytes(widths[2], "little")
        different.write_bytes(data)
    return different


def helper_site(app, name, args, method):
    token = f"06{helper(app, name):06X}"
    code = app.method(token).code
    require(len(code) == len(args) + 6 and code.startswith(args + b"\x28") and code.endswith(b"\x0a\x2a"),
            "wrong caller IL " + name)
    operand = f"{int.from_bytes(code[-5:-1], 'little'):08X}"
    require(app.reference(operand)[0] == method, "wrong helper MemberRef " + name)
    return token, f"IL_{len(args):04X}", operand


def contents(frame):
    return [[*item.row, item.event] for item in frame.events()][1:-1]


def check_math(core, frame, operation, math, offset, body):
    edges = [(1, "060014CA", "Half::op_Explicit", "return"),
             (offset, math, "MathF::" + operation, frame.outcome)]
    if frame.outcome == "return":
        edges.append((offset + 5, "060014A7", "Half::op_Explicit", "return"))
    require(len(edges) == len(frame.children), "unexpected Half child count " + operation)
    for child, (pos, callee, name, status) in zip(frame.children, edges):
        where = f"IL_{pos:04X}"
        opcode, _ = core.site(frame.row[6], where, callee)
        row = (frame.row[0], CORE, frame.row[6], where, callee, CORE, callee, "System." + name)
        require(isinstance(child, LinkedFrame) and child.row == row and child.outcome == status and
                opcode.startswith("28") and core.method(callee).ordinary_il() and
                core.method(callee).full_name == row[-1], "wrong nested IL " + operation)
    require(contents(frame.children[1]) == body, "wrong MathF body or exception order " + operation)


def audit(caller, core, spec, sites, dispatch, trace):
    app_sha = digest(caller)
    with closing(Image(caller, app_sha)) as app:
        rounding = helper_site(app, "Round", b"\x02\x03\x04", "Round")
        exponent = helper_site(app, "Exponent", b"\x02", "ILogB")
    frames = parse_events(line.split("\t") for line in trace.read_text().splitlines())
    roots = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[7].startswith("System.Half::"))
    selected = {sites[name][0][0] for name, _, _ in spec} | {rounding[0], exponent[0]}
    expected = []

    def take(entry, owner, site, root, operation, throws=False):
        token, il, operand = site
        qualified = "System.Half::" + operation
        expected.append(["Entry::" + owner, il, "28", operand, entry, token])
        expected.append([qualified, il, "20001" if throws else "20000", root, entry, token])
        frame = next(roots, None)
        row = (entry, app_sha, token, il, operand, CORE, root, qualified)
        outcome = "unwind" if throws else "return"
        require(frame and frame.row == row and frame.outcome == outcome and core.method(root).ordinary_il() and
                core.method(root).full_name == qualified, "missing original Half call " + entry)
        return frame

    for name, fault, _ in spec:
        entry = "Entry::" + name
        graph = Graph(entry, "MathF")
        (site,) = sites[name]
        target = "060014EB" if name == "Control" else "06001502"
        require(site[3] == target and core.method(target).full_name == site[4], "wrong reference target " + name)
        for i in range(len(INPUTS)):
            if name in NORMALIZE:
                frame = take(entry, "Exponent", exponent, "060014FE", "ILogB")
                require(contents(frame) == Exponent(entry, "Half").children(NORMALIZE[name][i]), "wrong ILogB path")
            if name == "Control":
                frame = take(entry, "Apply" + name, site[:3], target, "Truncate")
                check_math(core, frame, "Truncate", graph.truncate, 7, graph.children(5))
                continue
            frame = take(entry, "Apply" + name, site[:3], target, "ScaleB")
            check_math(core, frame, "ScaleB", "060006C9", 8, children(graph))
            if name == "EvenAndDirected" or fault:
                frame = take(entry, "Round", rounding, "060014EA", "Round", bool(fault))
                body = graph.children(4, mode=-1 if fault else i, invalid_digits=fault == "BadBoth")
                check_math(core, frame, "Round", graph.both, 9, body)
    require(next(roots, None) is None and expected == [r for r in dispatch if r[-1] in selected],
            "unexpected Half fallback or frame")


def run(hosts, runtime, out, replay):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec, ORACLE)
    rows, sites = observations(caller, spec, len(spec), ORACLE)
    print("caller", digest(caller), "CoreLib", CORE)
    actual, dispatch, trace = invoke(hosts, out, "linked", images, caller, rows)
    for name, values in rows.items():
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], "wrong result " + name)
    with closing(Image(runtime / "System.Private.CoreLib.dll", CORE)) as core:
        audit(caller, core, spec, sites, dispatch, trace)
    print("linked", len(actual), "rows", len(dispatch), "dispatch", len(trace.read_bytes().splitlines()), "events")

    isolated = {name: values for name, values in rows.items() if name.startswith("Raw") or name in NORMALIZE}
    for label, deps in (("bare", []), ("partial", images[:1])):
        actual, calls, trace = invoke(hosts, out, label, deps, caller, isolated)
        for name, values in isolated.items():
            require([actual[name, x] for x in INPUTS] == answers(name, values, "reject"), "fallback " + name)
        require(not calls and not trace.read_bytes(), label + " registry executed calls")
        print(label, len(actual), "rejected")

    different = wrong_exponent(caller, out, sites["Raw0"][0][2])
    selected = {name: rows[name] for name in ("Raw0", "Raw5", "Control")}
    actual, calls, trace = invoke(hosts, out, "wrong", images, different, selected)
    for name, values in selected.items():
        wanted = [(v, 0) for v in values] if name == "Control" else answers(name, values, "reject")
        require([actual[name, x] for x in INPUTS] == wanted, "wrong identity or recovery " + name)
    require(all(row[4] == "Entry::Control" for row in calls), "rejected method executed calls")
    with closing(Image(runtime / "System.Private.CoreLib.dll", CORE)) as core:
        audit(different, core, [item for item in spec if item[0] == "Control"], sites, calls, trace)
    print("wrong exponent", len(actual) - len(INPUTS), "rejected", len(INPUTS), "recovered")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
