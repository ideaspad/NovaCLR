"""Half arithmetic across MethodDef calls, C# 14 / .NET 10.0.14 win-x64.

python -B tests/compat/bcl_audit/half_round_frames.py --hosts BIN --runtime FX --out NEW
Add --replay OLD to use the existing caller and both Microsoft reference runs.
"""
import argparse
from contextlib import closing
from pathlib import Path
import sys

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from float_cases import ORACLE
from math_cases import choose
from migration import ROOT, require
from round_unary import observations, prepare
from scalar_cases import framework

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
from linked_events import LinkedFrame, parse_events


# Resolved Half MethodDef, intermediate floating-point MethodDef and its declaring type.
ROUTES = {
    "Round": ("060014E7", "060006C3", "MathF::Round"),
    "Digits": ("060014E8", "060006C4", "MathF::Round"),
    "Mode": ("060014E9", "060006C5", "MathF::Round"),
    "Both": ("060014EA", "060006C6", "MathF::Round"),
    "Truncate": ("060014EB", "060006C8", "MathF::Truncate"),
    "DegreesToRadians": ("0600154C", "06001E48", "Single::DegreesToRadians"),
    "RadiansToDegrees": ("0600154D", "06001E49", "Single::RadiansToDegrees"),
    "Ieee754Remainder": ("060014FD", "060006BA", "MathF::IEEERemainder"),
}
# Pairs of raw binary16 words. Preserve NaN payloads, signed zero and subnormals.
VECTORS = (
    ((0, 0x8000, 1, 0x83FF, 0x0400), (0x4000, 0x4000, 2, 1, 0x8000)),
    ((0x3800, 0xBE00, 0x4100, 0xC300, 0x4480), (0x3C00,) * 5),
    ((0x37FF, 0x3801, 0xBD00, 0x7BFF, 0xFBFF), (0x4000, 0xC000, 0xBC00, 0x7C00, 0)),
    ((0x7C00, 0xFC00, 0x7C01, 0xFE52, 0x3C00), (1, 0x4000, 0x7E08, 0xFC01, 0x7C43)),
)
# Capture the MemberRef in the method containing the actual Half call.
SITES = """
    private static MidpointRounding ChooseMode(int x) => x switch
    {
        0 => MidpointRounding.ToEven,
        1 => MidpointRounding.AwayFromZero,
        -1 => MidpointRounding.ToZero,
        int.MinValue => MidpointRounding.ToNegativeInfinity,
        _ => MidpointRounding.ToPositiveInfinity
    };
""" + ORACLE.replace("owner.GetMethod(name)", 'owner.GetMethod("Apply" + name)')


def word(values):
    return "BitConverter.UInt16BitsToHalf((ushort)(" + choose([hex(v) for v in values]) + "))"


def case(kind, group, fault="", inline=False, raw=False):
    left, right = VECTORS[group]
    name = f"{kind}{group}{fault}" + ("Raw" if raw else "Inline" if inline else "")
    operation = "Round" if kind in ("Digits", "Mode", "Both") else kind
    params, forwarded, arguments, actuals = ["Half h"], ["h"], ["h"], [word(left)]
    # Include large values whose low 16 bits would pass a truncated range test.
    invalid = choose(["65536", "-1", "int.MinValue", "int.MaxValue", "65538"])
    if kind in ("Digits", "Both"):
        params.append("int digits")
        forwarded.append("digits")
        arguments.append("digits")
        actuals.append(invalid if fault in ("BadDigits", "BadBoth") else choose(["0", "1", "2", "5", "6"]))
    if kind in ("Mode", "Both"):
        params.append("int mode" if inline else "MidpointRounding mode")
        forwarded.append("mode")
        arguments.append("(MidpointRounding)mode" if inline else "mode")
        if fault in ("BadMode", "BadBoth"):
            actuals.append(f"(MidpointRounding)({invalid})")
        else:
            actuals.append(choose(["0", "1", "2", "3", "4"]) if inline else "ChooseMode(x)")
    if kind == "Ieee754Remainder":
        params.append("Half other")
        forwarded.append("other")
        arguments.append("other")
        actuals.append(word(right))

    call = f"{name}({', '.join(actuals)})"
    result = (f"BitConverter.HalfToUInt16Bits(Apply{call})" if raw else
              f"BitConverter.SingleToInt32Bits(Wide{call})")
    body = f"return {result};"
    if fault:
        body = (f"try {{ {body} }} "
                'catch (ArgumentOutOfRangeException e) { return e.ParamName == "digits" ? e.HResult : 1; } '
                'catch (ArgumentException e) { return e.ParamName == "mode" ? e.HResult : 2; }')
    signature = ", ".join(params)
    code = f"public static Half Apply{name}({signature}) => Half.{operation}({', '.join(arguments)});"
    if not raw:
        code += f"\n    private static float Wide{name}({signature}) => (float)Apply{name}({', '.join(forwarded)});"
    code += f"\n    public static int {name}(int x) {{ {body} }}"
    return name, (kind, fault), code


def methods():
    for kind in ROUTES:
        for group in range(len(VECTORS)):
            yield case(kind, group)
    for kind, fault in (("Digits", "BadDigits"), ("Mode", "BadMode"),
                        ("Both", "BadMode"), ("Both", "BadBoth")):
        yield case(kind, 1, fault)
    # Keep the mode TypeRef only on the framework MemberRef for the wrong-enum test.
    yield case("Mode", 1, inline=True)
    # Without the widening step, an unrelated missing Single converter cannot mask a native fallback.
    for kind in ROUTES:
        yield case(kind, 2, inline=True, raw=True)


def audit(core, caller, spec, sites, dispatch, trace):
    app = digest(caller)
    targets = {route[0] for route in ROUTES.values()}
    frames = list(parse_events(line.split("\t") for line in trace.read_text().splitlines()))
    roots = [frame for frame in frames if isinstance(frame, LinkedFrame) and frame.row[6] in targets]
    require(len(roots) == len(spec) * len(INPUTS), "missing or unexpected Half frames")
    callers = {sites[name][0][0] for name, _, _ in spec}
    observed = [row for row in dispatch if row[-1] in callers]
    expected = []
    for index, (name, (kind, fault), _) in enumerate(spec):
        entry = "Entry::" + name
        root, scalar, label = ROUTES[kind]
        (method, at, member, token, qualified, _), = sites[name]
        definition = core.method(root)
        require(token == root and definition.ordinary_il() and definition.full_name == qualified and
                qualified.startswith("System.Half::"), "wrong reference site " + name)
        status = "unwind" if fault else "return"
        expected.extend([["Entry::Apply" + name, at, "28", member, entry, method],
                         [qualified, at, "20001" if fault else "20000", root, entry, method]] * len(INPUTS))
        # The original Half IL widens each value, calls MathF or Single and narrows only on success.
        offset = {"Digits": 8, "Mode": 8, "Both": 9, "Ieee754Remainder": 14}.get(kind, 7)
        edges = [(1, "060014CA", "Half::op_Explicit", "return")]
        if kind == "Ieee754Remainder":
            edges.append((8, "060014CA", "Half::op_Explicit", "return"))
        edges.append((offset, scalar, label, status))
        if not fault:
            edges.append((offset + 5, "060014A7", "Half::op_Explicit", "return"))
        for il, target, child_name, _ in edges:
            opcode, _ = core.site(root, f"IL_{il:04X}", target)
            callee = core.method(target)
            require(opcode.startswith("28") and callee.ordinary_il() and
                    callee.full_name == "System." + child_name, "unexpected CoreLib target " + name)
        for frame in roots[index * len(INPUTS):(index + 1) * len(INPUTS)]:
            require(frame.row == (entry, app, method, at, member, CORE, root, qualified)
                    and frame.outcome == status, "wrong Half dispatch " + name)
            require(len(frame.children) == len(edges), "wrong nested call count " + name)
            for child, (il, target, child_name, outcome) in zip(frame.children, edges):
                row = (entry, CORE, root, f"IL_{il:04X}", target, CORE, target, "System." + child_name)
                require(isinstance(child, LinkedFrame) and child.row == row and child.outcome == outcome,
                        "wrong original IL call " + name)
            thrown = [e.row[6] for e in frame.events() if e.event == "throw"]
            wanted = ["0600244D" if fault == "BadMode" else "06002462"] if fault else []
            require(thrown == wanted, "wrong ThrowHelper or exception order " + name)
    require(expected == observed, "unexpected Half dispatch or fallback")


def run(hosts, runtime, out, replay):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec, SITES)
    rows, sites = observations(caller, spec, len(spec), SITES)
    print("caller", digest(caller), "CoreLib", CORE)
    actual, dispatch, trace = invoke(hosts, out, "linked", images, caller, rows)
    for name, values in rows.items():
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], "wrong result " + name)
    with closing(Image(runtime / "System.Private.CoreLib.dll", CORE)) as core:
        audit(core, caller, spec, sites, dispatch, trace)
    print("linked", len(actual), "rows", len(ROUTES), "Half methods", len(dispatch), "dispatch events")

    isolated = {name: values for name, values in rows.items() if name.endswith("Raw")}
    for label, deps in (("bare", []), ("partial", images[:1])):
        actual, calls, trace = invoke(hosts, out, label, deps, caller, isolated)
        for name, values in isolated.items():
            require([actual[name, x] for x in INPUTS] == answers(name, values, "reject"), "fallback " + name)
        require(not calls and not trace.read_bytes(), label + " registry executed calls")
        print(label, len(actual), "rejected")

    # Change only the enum TypeRef in a private copy, keeping the Int32 backing width.
    different = out / "wrong-enum" / caller.name
    different.parent.mkdir()
    data = caller.read_bytes()
    old = b"MidpointRounding\0"
    require(data.count(old) == 1, "ambiguous mode TypeRef")
    different.write_bytes(data.replace(old, b"DayOfWeek".ljust(len(old), b"\0")))
    bad = ("Mode1Inline", "Both0")
    selected = {name: rows[name] for name in (*bad, "Digits0")}
    actual, calls, trace = invoke(hosts, out, "wrong", images, different, selected)
    for name, values in selected.items():
        wanted = answers(name, values, "reject") if name in bad else [(v, 0) for v in values]
        require([actual[name, x] for x in INPUTS] == wanted, "wrong identity or recovery " + name)
    require(all(row[4] == "Entry::Digits0" for row in calls), "rejected method executed calls")
    with closing(Image(runtime / "System.Private.CoreLib.dll", CORE)) as core:
        audit(core, different, [item for item in spec if item[0] == "Digits0"], sites, calls, trace)
    print("wrong enum", len(bad) * len(INPUTS), "rejected", len(INPUTS), "recovered")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
