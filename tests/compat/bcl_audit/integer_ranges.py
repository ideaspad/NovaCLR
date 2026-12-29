"""Compare closed integer INumber<T> calls on both Windows x64 hosts.

Run with --hosts DIR --runtime FX --out NEW. Graph checks use
bcl_integer_ranges_probe.exe in DIR when built. Pass --probe EXE to
require a specific probe, --baseline DIR to pin predecessor behavior,
or --replay DIR to reuse the SDK 10.0.403 / .NET 10.0.14 reference.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, INPUTS, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


APP = "29ff847c79f3e2464ecf786be18be22b4bae622147a44648ecb6b8c0e707bc72"
ORACLE = "76530f09b1a22937d2c20574b57610746d14faf4ed6fabecae3a953640b9dc69"

# Owner, keyword, input, two ordered bounds, sign, and negative minimum when signed.
TYPES = {
    "SByte":  ("sbyte", "(sbyte)(x * 79 + (x >> 25))", "(sbyte)-13", "(sbyte)17", "(sbyte)-1", "sbyte.MinValue"),
    "Byte":   ("byte", "(byte)x", "(byte)3", "(byte)201", "(byte)0", ""),
    "Int16":  ("short", "(short)(x * 779 + (x >> 23))", "(short)-73", "(short)261", "(short)-1", "short.MinValue"),
    "UInt16": ("ushort", "(ushort)x", "(ushort)13", "(ushort)51713", "(ushort)0", ""),
    "Int32":  ("int", "x", "-37", "93", "-1", "int.MinValue"),
    "UInt32": ("uint", "(uint)x", "13u", "0x80000017u", "0u", ""),
    "Int64":  ("long", "(long)x << 32", "-0x1_10000001L", "0x1_20000001L", "-1L", "long.MinValue"),
    "UInt64": ("ulong", "(ulong)(uint)x << 32", "0x1_00000017UL", "0x80000000_00000017UL", "0UL", ""),
    "IntPtr": ("nint", "(nint)x", "(nint)(-5)", "(nint)29", "(nint)(-1)", "unchecked((nint)long.MinValue)"),
    "UIntPtr": ("nuint", "(nuint)(uint)x", "(nuint)7", "(nuint)231", "(nuint)0", ""),
}


def sample(source):
    roots, rows = [], []
    for owner, (keyword, x, low, high, sign, minimum) in TYPES.items():
        def emit(op, body):
            name = op + owner
            roots.append(f"public static int {name}(int x) {body}")
            rows.append(f"Row(nameof({name}), {name});")

        def call(op, *args):
            value = f"{op}<{keyword}>({', '.join(args)})"
            if keyword in ("long", "ulong"):
                return f"Fold({value})"
            return f"(int){value}"

        emit("Limit", "=> " + call("Limit", x, low, high) + ";")
        emit("Range", "=> " + call("Range", x, low, high) + ";")
        emit("Signed", "=> " + call("Signed", x, sign) + ";")
        emit("Invalid", "{" + f" try {{ return {call('Limit', x, high, low)}; }} " +
             "catch (ArgumentException e) { return e.HResult ^ x; } }")
        if minimum:
            positive = f"({keyword})1"
            emit("Overflow", "{" + f" try {{ return {call('Signed', minimum, positive)}; }} " +
                 "catch (OverflowException e) { return e.HResult ^ x; } }")
    return (source.read_text(encoding="utf8").replace("/*ROOTS*/", "\n    ".join(roots))
            .replace("/*ROWS*/", "\n        ".join(rows)))


# MethodDef RIDs of direct implementations in the pinned CoreLib image.
ORDER = ("Clamp", "CopySign", "MaxNumber", "MinNumber", "Max", "Min", "Sign")
BODIES = {
    "SByte": (0x1D47, 0x1D48, 0x1D4A, 0x1D4C, 0x1D49, 0x1D4B, 0x1D4D),
    "Byte": (0x0DC9, 0x0DCA, 0x0DCC, 0x0DCE, 0x0DCB, 0x0DCD, 0x0DCF),
    "Int16": (0x1613, 0x1614, 0x1616, 0x1618, 0x1615, 0x1617, 0x1619),
    "UInt16": (0x279A, 0x279B, 0x279D, 0x279F, 0x279C, 0x279E, 0x27A0),
    "Int32": (0x16A5, 0x16A6, 0x16A8, 0x16AA, 0x16A7, 0x16A9, 0x16AB),
    "UInt32": (0x282B, 0x282C, 0x282E, 0x2830, 0x282D, 0x282F, 0x2831),
    "Int64": (0x1737, 0x1738, 0x173A, 0x173C, 0x1739, 0x173B, 0x173D),
    "UInt64": (0x28BC, 0x28BD, 0x28BF, 0x28C1, 0x28BE, 0x28C0, 0x28C2),
    "IntPtr": (0x1885, 0x1886, 0x1888, 0x188A, 0x1887, 0x1889, 0x188B),
    "UIntPtr": (0x2A11, 0x2A12, 0x2A14, 0x2A16, 0x2A13, 0x2A15, 0x2A17),
}
EXTREMA = ("MaxNumber", "MinNumber")
SPECIAL = {
    "Mixed": ("Int64", (*EXTREMA, "Clamp")),
    "OwnerUInt": ("UInt32", ("MinNumber", "MaxNumber", "Clamp")),
    "OwnerInt": ("Int32", ("MinNumber", "MaxNumber", "Clamp")),
    "OwnerOrder": ("Int32", ("Max", "Min", "Sign")),
    "EqualBounds": ("Int32", ("Clamp",)),
    "FloatControl": ("", ()),
    "Repeated": ("UInt32", ("Clamp", "Clamp")),
    "Recover": ("Int32", ("Clamp", *EXTREMA)),
}


def cases():
    routes = {}
    for owner, (*_, minimum) in TYPES.items():
        for name, ops in (("Limit", ("Clamp",)), ("Range", EXTREMA),
                          ("Signed", ("CopySign",)), ("Invalid", ("Clamp",))):
            routes[name + owner] = (owner, ops)
        if minimum:
            routes["Overflow" + owner] = (owner, ("CopySign",))
    return {**routes, **SPECIAL}


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/IntegerRanges.dll"
    if not replay:
        source = sample(Path(__file__).with_name("IntegerRanges.cs.in"))
        built = build(folder / "client", "IntegerRanges", source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(built == dll, "wrong caller")
        data = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=120)
        (folder / "oracle.tsv").write_bytes(data)
    require(digest(dll) == APP and digest(folder / "oracle.tsv") == ORACLE, "wrong input or SDK")
    answers = {}
    for line in (folder / "oracle.tsv").read_text().splitlines():
        kind, name, *values = line.split("\t")
        require(kind == "Entry" and name not in answers and len(values) == 5, "invalid reference")
        answers[name] = list(map(int, values))
    require(list(answers) == list(cases()), "missing range case")
    return dll, answers


def target(owner, op):
    token = f"0600{BODIES[owner][ORDER.index(op)]:04X}"
    label = op
    if op in EXTREMA or (op == "CopySign" and not TYPES[owner][-1]):
        cli = {"IntPtr": "nint", "UIntPtr": "nuint"}.get(owner, "System." + owner)
        label = f"System.Numerics.INumber<{cli}>.{op}"
    return token, f"System.{owner}::{label}"


def verify_events(out, dispatch, managed):
    pairs = iter((dispatch[i - 1], row) for i, row in enumerate(dispatch) if row[2] in ("20000", "20001"))
    adapters = [row for row in dispatch if row[2] == "10119"]
    require(len(adapters) == 15 and all(r[4] == "Entry::FloatControl" for r in adapters), "generic adapter")
    records = [line.split("\t") for line in managed.read_text().splitlines()]
    roots = iter(r for r in records if r[1] == APP and (len(r) == 8 or r[8] == "enter"))
    visited = Counter()
    for name, (owner, ops) in cases().items():
        entry = "Entry::" + name
        for _ in INPUTS:
            for op in ops:
                call, result = next(pairs)
                token, label = target(owner, op)
                failed = name.startswith(("Invalid", "Overflow")) or (name == "Recover" and op == "Clamp")
                # The established Int32 method-variable route reports scalar
                # completion at the call. Typed graphs start at constrained.
                scalar = name in ("RangeInt32", "Recover") and op in EXTREMA
                offset = int(call[1][3:], 16) - (0 if scalar else 6)
                site = f"IL_{offset:04X}"
                require(call[2] == "28" and call[3].startswith("0A") and call[4] == entry and
                        result == [label, site, "20001" if failed else "20000", token, entry, call[5]],
                        f"wrong dispatch {entry} {op}")
                expected = [entry, APP, call[5], site, call[3], CORE, token, label]
                require(next(roots) == expected + ([] if scalar else ["enter"]), "different physical root")
                visited[owner, op] += 1
    require(next(pairs, None) is None and next(roots, None) is None and len(visited) == 43 and
            sum(visited.values()) == 365, "wrong physical coverage")
    stack, totals, services, methods = [], Counter(), Counter(), Counter()
    for row in records:
        require(row[5] == CORE, "wrong implementation image")
        if len(row) == 8:
            require(not stack and row[0] in ("Entry::RangeInt32", "Entry::Recover"), "unexpected scalar edge")
            totals["scalar"] += 1
            continue
        event = row[8]
        totals[event] += 1
        if event == "enter":
            require((row[1] == APP and not stack) or
                    (stack and row[1] == CORE and row[2] == stack[-1][6]), "bad parent")
            methods[row[7]] += 1
            stack.append(row[:8])
        elif event in ("return", "unwind"):
            require(stack and stack.pop() == row[:8], "unpaired nested frame")
        elif event in ("throw", "service"):
            require(stack and row[1] == CORE and row[2] == stack[-1][6], "orphan service or throw")
            if event == "service":
                services[row[7]] += 1
            else:
                require(row[6:] == [stack[-1][6], stack[-1][7], "throw"], "wrong exception origin")
        else:
            raise AssertionError("invalid event " + event)
    require(not stack and totals == {"enter": 895, "return": 680, "throw": 80, "unwind": 215,
                                     "service": 215, "scalar": 60}, "unbalanced trace")
    require(services == {"System.SR::GetResourceString": 80, "System.SR::Format": 55,
                         "System.ArgumentException::.ctor": 55, "System.OverflowException::.ctor": 25},
            "unexpected services")
    require([methods["System.Math::" + name] for name in
             ("Clamp", "Max", "Min", "Sign", "ThrowMinMaxException", "ThrowNegateTwosCompOverflow")] ==
            [135, 65, 65, 5, 55, 25], "wrong Math calls")
    with (out / "observed.tsv").open("x", encoding="ascii", newline="") as stream:
        stream.write("receiver\tslot\ttarget\tmethod\tcalls\n")
        for (owner, op), count in sorted(visited.items()):
            token, label = target(owner, op)
            stream.write(f"{owner}\t{op}\t{token}\t{label}\t{count}\n")
    print("PASS 43 concrete targets, 365 roots, 895 managed entries, 55 argument and 25 overflow throws")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    controls = {"LimitInt32", "RangeInt32", "SignedInt32", "InvalidInt32",
                "OverflowInt32", "EqualBounds", "FloatControl", "Recover"}
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        if not hosts:
            continue
        result, dispatch, managed = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            for value, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                rejected = label == "before" and name not in controls
                wanted = (sentinel, 5) if rejected else (expected, 0)
                require(result[name, value] == wanted, f"{label} {name} input={value}")
        print("PASS", label, len(result), "rows", Counter(item[1] for item in result.values()))
        if label == "after":
            verify_events(out, dispatch, managed)
    probe = args.probe or args.hosts / "bcl_integer_ranges_probe.exe"
    if args.probe is not None or probe.is_file():
        proc = subprocess.run([probe.resolve(), dll, *deps], capture_output=True, timeout=240)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(not proc.returncode, "range probe failed")
        print(proc.stdout.decode().strip())
    else:
        print(f"SKIP graph checks, missing {probe}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field in ("hosts", "runtime", "out"), type=Path)
    check(parser.parse_args())
