"""Replay CoreLib Round and Truncate graphs on Windows x64 against .NET 10.0.14.

Pass --hosts DIR --runtime FX --out NEW. Use --replay DIR to reuse the
caller, both .NET observations and the original IL sites in DIR.
"""

import argparse
from pathlib import Path

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from float_cases import ORACLE
from math_cases import choose
from migration import require
from round_graph import Graph, TARGETS, bitcast
from round_unary import BITS, framework, observations, prepare


# Record both catch handlers directly from the reference IL, including callvirt.
SITES = ORACLE.replace("il[i] != 0x28", "(il[i] != 0x28 && il[i] != 0x6F)").replace(
    "if (!target.IsStatic)", "if (target.IsStatic != (il[i] == 0x28))"
)


def methods():
    for owner, (width, *_) in TARGETS.items():
        single = width == 32
        kind = "Single" if single else "Double"
        limit = 6 if single else 15
        modes = choose(["0", "1", "2", "3", "4"])
        mode = f"(MidpointRounding)({modes})"
        digits = choose(["0", "1", "2", str(limit - 1), str(limit)])
        regular = choose(["-0.5", "1.25", "-0.0049", "-1.23456789", "0.00000019"])
        halves = choose(["-0.5", "-2.5", "-0.5", "-1.2", "-0.9"])
        edge = choose(["-0.0", "0.5", "-0.00001", "-1.0", "0.000001"])
        bad = choose(["-1", "5", "int.MinValue", "int.MaxValue", "6"])
        out = choose(["-1", str(limit + 1), "int.MinValue", "int.MaxValue", "-2"])
        huge = "1e8" if single else "1e16"
        special = choose([f"{kind}.NaN", f"{kind}.PositiveInfinity", f"{kind}.NegativeInfinity",
                          huge, "-" + huge])
        # Keep the payloads in integer storage until the call. Casting a C#
        # floating constant would quiet the signaling NaN before Truncate.
        cast = "int" if single else "long"
        words = choose([f"unchecked(({cast})0x{BITS[width][i]:X}UL)" for i in (18, 17, 1, 10, 11)])
        raw = f"BitConverter.Int{width}BitsTo{kind}({words})"
        for test, value, args in (
                ("Digits", regular, f", {digits}"),
                ("Mode", halves, f", {mode}"),
                ("Both", regular, f", {digits}, {mode}"),
                ("Special", special, f", 0, (MidpointRounding)({bad})"),
                ("Truncate", edge, ""),
                ("Tails", special, ""),
                ("RawTruncate", raw, ""),
                ("RawToZero", raw, ", MidpointRounding.ToZero"),
                ("ModesAtLimit", special, f", {mode}"),
                ("BadDigits", special, f", {out}"),
                ("BadMode", regular, f", (MidpointRounding)({bad})"),
                ("BothBad", regular, f", {out}, (MidpointRounding)({bad})"),
                ("ScaleBad", halves, f", {digits}, (MidpointRounding)({bad})")):
            operation = "Truncate" if test in ("Truncate", "Tails", "RawTruncate") else "Round"
            call = f"{owner}.{operation}(({kind})({value}){args})"
            throws = test in ("BadDigits", "BadMode", "BothBad", "ScaleBad")
            for word in (("Lo",) if single or throws else ("Lo", "Hi")):
                name = f"{owner}_{test}_{word}"
                if throws:
                    body = (f"try {{ return (int){call}; }} "
                            'catch (ArgumentOutOfRangeException e) { '
                            'return e.ParamName == "digits" ? e.Message.Length : -1; } '
                            'catch (ArgumentException e) { return e.ParamName == "mode" ? -e.Message.Length : 1; }')
                else:
                    bits = f"BitConverter.{kind}ToInt{width}Bits({call})"
                    expr = bits if word == "Lo" else f"((ulong){bits} >> 32)"
                    body = f"return unchecked((int){expr});"
                yield name, (owner, test, word), f"public static int {name}(int x) {{ {body} }}"


def audit(caller, spec, sites, dispatch, trace):
    app = digest(caller)
    expected, calls = [], []
    for name, (owner, test, _), _ in spec:
        entry = "Entry::" + name
        graph = Graph(entry, owner)
        bad_digits = test in ("BadDigits", "BothBad")
        bad_mode = test in ("BadMode", "ScaleBad", "BothBad", "Special")
        throws = bad_digits or test in ("BadMode", "ScaleBad")
        mode_only = test in ("Mode", "BadMode", "ModesAtLimit", "RawToZero")
        if test in ("Truncate", "Tails", "RawTruncate"):
            route = 5
        elif test in ("Digits", "BadDigits"):
            route = 2
        else:
            route = 3 if mode_only else 4
        root = TARGETS[owner][route]
        label = "System." + owner + ("::Truncate" if route == 5 else "::Round")
        tag = "0C" if graph.single else "0D"
        shape = {2: ("0002", "08"), 3: ("0002", "1149"), 4: ("0003", "081149"), 5: ("0001", "")}
        prefix, suffix = shape[route]
        operands = [(root, label, prefix + tag + tag + suffix)]
        raw = test in ("RawTruncate", "RawToZero")
        if raw:
            operands.insert(0, ("06000D4C", "System.BitConverter::Int32BitsToSingle", "00010C08") if graph.single
                            else ("06000D4A", "System.BitConverter::Int64BitsToDouble", "00010D0A"))
        if throws:
            operands += [
                ("06000C8F", "System.ArgumentException::get_ParamName", "20000E"),
                ("06000989", "System.String::op_Equality", "0002020E0E"),
                ("060005AE", "System.Exception::get_Message", "20000E"),
                ("060009E2", "System.String::get_Length", "200008"),
            ] * 2
        else:
            operands.append(("06000D4B", "System.BitConverter::SingleToInt32Bits", "0001080C") if graph.single
                            else ("06000D49", "System.BitConverter::DoubleToInt64Bits", "00010A0D"))
        require([tuple(row[3:]) for row in sites[name]] == operands, "wrong reference sites in " + name)
        original = sites[name]
        if throws:
            original = original[:1] + (original[1:5] if bad_digits else original[5:])
        for index in range(len(INPUTS)):
            mode = -1 if bad_mode else (index if test in ("Mode", "ModesAtLimit", "Both") else 0)
            if test == "RawToZero":
                mode = 2
            for i, (method, at, member, target, api, _) in enumerate(original, start=-int(raw)):
                opcode = "6F" if throws and i in (1, 3, 4) else "28"
                calls.append([entry, at, opcode, member, entry, method])
                if i < 0:
                    calls.append([entry, at, "100A3", "0000003C" if graph.single else "0000003D", entry, method])
                    continue
                if throws and i in (1, 3):
                    # ParamName and Message remain services. The string equality check uses CoreLib IL.
                    kind = "10089" if i == 1 else "10048"
                    calls.append([entry, at, kind, "0000000A" if i == 1 else "00000000", entry, method])
                    continue
                fail = not i and throws
                calls.append([api, at, "20001" if fail else "20000", target, entry, method])
                frame = [entry, app, method, at, member, CORE, target, api]
                if not i:
                    body = graph.children(route, mode=mode, special=test == "Special", invalid_digits=bad_digits)
                elif throws and i == 2:
                    body = graph.call(target, 2, "06000987", "String::Equals")
                elif throws:
                    body = []
                else:
                    body = [bitcast(entry, target, "2B000237" if graph.single else "2B000235")]
                expected.extend([frame + ["enter"], *body, frame + ["unwind" if fail else "return"]])
    require(calls == dispatch, "unexpected entry dispatch")
    actual = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    require(expected == actual, "unexpected or missing CoreLib call")
    return len(calls), len(expected)


def run(hosts, runtime, out, replay=None):
    spec = list(methods())
    images = framework(runtime)
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec, SITES)
    rows, sites = observations(caller, spec, 70, SITES)
    print("RoundCases", digest(caller), "CoreLib", CORE)
    actual, calls, trace = invoke(hosts, out, "linked", images, caller, rows)
    for name, values in rows.items():
        require([actual[name, x] for x in INPUTS] == [(value, 0) for value in values], "wrong result at " + name)
    dispatch, events = audit(caller, spec, sites, calls, trace)
    print("linked", len(actual), "rows", dispatch, "dispatch", events, "managed events")

    # A partial registry must reject binding before any call, including before a catch block.
    selected = {name: values for name, values in rows.items()
                if name.endswith(("_Digits_Lo", "_Mode_Lo", "_Both_Lo", "_Truncate_Lo", "_BothBad_Lo"))}
    actual, calls, trace = invoke(hosts, out, "partial", images[:1], caller, selected)
    for name, values in selected.items():
        require([actual[name, x] for x in INPUTS] == answers(name, values, "reject"), "wrong rejection at " + name)
    require(not calls and not trace.read_bytes(), "partial registry executed a call")
    print("partial", len(actual), "rejected")

    # Change only the application TypeRef on a private copy. Both enums have an
    # Int32 backing field. The unaffected digits overload must still run after
    # the failed lookups, using the exact same core image and host context.
    data = caller.read_bytes()
    old = b"MidpointRounding\0"
    require(data.count(old) == 1, "ambiguous enum reference")
    wrong = out / "wrong-enum" / caller.name
    wrong.parent.mkdir()
    wrong.write_bytes(data.replace(old, b"DayOfWeek".ljust(len(old), b"\0")))
    rejected = {name: values for name, values in rows.items() if name.endswith(("_Mode_Lo", "_Both_Lo"))}
    controls = [item for item in spec if item[1][1:] == ("Digits", "Lo")]
    selected = {**rejected, **{name: rows[name] for name, _, _ in controls}}
    actual, calls, trace = invoke(hosts, out, "wrong", images, wrong, selected)
    for name, values in selected.items():
        expected = answers(name, values, "reject") if name in rejected else [(value, 0) for value in values]
        require([actual[name, x] for x in INPUTS] == expected, "wrong enum response at " + name)
    audit(wrong, controls, sites, calls, trace)
    print("wrong enum", len(rejected) * len(INPUTS), "rejected", len(controls) * len(INPUTS), "recovered")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
