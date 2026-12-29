"""Compare constrained Decimal, Int128 and UInt128 operations on both Windows x64 hosts.

Run with --hosts DIR --runtime FX --out NEW. Pass --baseline DIR to pin
predecessor behavior, --probe EXE for graph checks, or --replay DIR to
reuse the SDK 10.0.403 / .NET 10.0.14 reference.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, INPUTS, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


APP = "a8107dd09ee7f5a5e44bd2afbd25df785b69cc01340bb56e0e5ce0a7978ea80a"
ORACLE = "c2c7c6fc4a4a1a00b4c709c8d097be19dffbd2f8fa64099324bde4e4000d7933"

VALUES = ("Decimal", "Int128", "UInt128")
COMPARE = {"Less": "<", "LessEqual": "<=", "Greater": ">", "GreaterEqual": ">="}
EQUAL = {"Equal": "==", "Different": "!="}
CHECK = ("IsNegative", "IsPositive", "IsFinite", "IsComplexNumber", "IsImaginaryNumber",
         "IsNaN", "IsInfinity", "IsNegativeInfinity", "IsPositiveInfinity", "IsRealNumber", "IsSubnormal")
WIDE = ("IsEvenInteger", "IsOddInteger", "IsCanonical", "IsInteger")
EXTREMA = ("Max", "Min", "MaxNumber", "MinNumber")
MAGNITUDE = ("MaxMagnitude", "MinMagnitude", "MaxMagnitudeNumber", "MinMagnitudeNumber")
EXTRA = ("Invalid", "CheckedInt", "Direct", "ScopeDecimal", "ScopeInt128", "ScopeUInt128",
         "Multiple", "Choose", "Shared", "CreateDecimal", "CreateInt128", "CreateUInt128")


def methods():
    for key, op in COMPARE.items():
        yield key, "IComparisonOperators<T, T, bool>", "bool", f"a {op} b", 2, VALUES
    for key, op in EQUAL.items():
        yield key, "IEqualityOperators<T, T, bool>", "bool", f"a {op} b", 2, VALUES
    yield "Plus", "IUnaryPlusOperators<T, T>", "T", "+a", 1, VALUES
    yield "Negate", "IUnaryNegationOperators<T, T>", "T", "-a", 1, ("Decimal",)
    for name in CHECK + WIDE:
        yield name, "INumberBase<T>", "bool", f"T.{name}(a)", 1, VALUES[1:] if name in WIDE else VALUES
    for name in EXTREMA:
        yield name, "INumber<T>", "T", f"T.{name}(a, b)", 2, VALUES
    for name in MAGNITUDE:
        yield name, "INumberBase<T>", "T", f"T.{name}(a, b)", 2, ("Decimal", "UInt128")
    yield "Abs", "INumberBase<T>", "T", "T.Abs(a)", 1, ("Decimal", "UInt128")
    yield "CopySign", "INumber<T>", "T", "T.CopySign(a, b)", 2, ("Decimal", "UInt128")
    yield "Clamp", "INumber<T>", "T", "T.Clamp(a, b, c)", 3, ("Decimal",)
    yield "Sign", "INumber<T>", "int", "T.Sign(a)", 1, ("Decimal",)


def sample(source):
    helpers, roots, names = [], [], []
    for name, constraint, result, expr, count, owners in methods():
        args = ", ".join(("T a", "T b", "T c")[:count])
        helpers.append(f"private static {result} {name}Of<T>({args}) where T : {constraint} => {expr};")
        for owner in owners:
            values = ", ".join((owner + "Left(x)", owner + "Right(x)", "9.00m")[:count])
            call = f"{name}Of({values})"
            if result == "bool":
                call += " ? 1 : -1"
            elif result == "T":
                call = f"Fold({call})"
            names.append(owner + name)
            roots.append(f"public static int {owner}{name}(int x) => {call};")
    rows = [f"Row(nameof({name}), {name});" for name in (*names, *EXTRA)]
    return (source.read_text(encoding="utf8").replace("/*OPERATIONS*/", "\n    ".join(helpers))
            .replace("/*ROOTS*/", "\n    ".join(roots)).replace("/*ROWS*/", "\n        ".join(rows)))


# Physical MethodDef rows of Decimal, Int128, UInt128, from the static
# interface maps in the pinned .NET 10.0.14 Windows x64 implementation.
BODIES = {
    "op_LessThan": (0x03F1, 0x17D8, 0x2961),
    "op_LessThanOrEqual": (0x03F2, 0x17D9, 0x2962),
    "op_GreaterThan": (0x03F3, 0x17DA, 0x2963),
    "op_GreaterThanOrEqual": (0x03F4, 0x17DB, 0x2964),
    "op_Equality": (0x03EF, 0x17E0, 0x2969),
    "op_Inequality": (0x03F0, 0x17E1, 0x296A),
    "op_UnaryPlus": (0x03E6, 0x1823, 0x29AB),
    "op_UnaryNegation": (0x03E7, None, None),
    "IsNegative": (0x042C, 0x1801, 0x298A),
    "IsPositive": (0x0430, 0x1805, 0x298E),
    "IsFinite": (0x0427, 0x17FC, 0x2985),
    "IsComplexNumber": (0x0425, 0x17FA, 0x2983),
    "IsImaginaryNumber": (0x0428, 0x17FD, 0x2986),
    "IsNaN": (0x042B, 0x1800, 0x2989),
    "IsInfinity": (0x0429, 0x17FE, 0x2987),
    "IsNegativeInfinity": (0x042D, 0x1802, 0x298B),
    "IsPositiveInfinity": (0x0431, 0x1806, 0x298F),
    "IsRealNumber": (0x0432, 0x1807, 0x2990),
    "IsSubnormal": (0x0433, 0x1808, 0x2991),
    "IsEvenInteger": (None, 0x17FB, 0x2984),
    "IsOddInteger": (None, 0x1804, 0x298D),
    "IsCanonical": (None, 0x17F9, 0x2982),
    "IsInteger": (None, 0x17FF, 0x2988),
    "Max": (0x0418, 0x17ED, 0x2976),
    "Min": (0x041A, 0x17EF, 0x2978),
    "MaxNumber": (0x0419, 0x17EE, 0x2977),
    "MinNumber": (0x041B, 0x17F0, 0x2979),
    "MaxMagnitude": (0x0435, None, 0x2993),
    "MinMagnitude": (0x0437, None, 0x2995),
    "MaxMagnitudeNumber": (0x0436, None, 0x2994),
    "MinMagnitudeNumber": (0x0438, None, 0x2996),
    "Abs": (0x0420, None, 0x297E),
    "CopySign": (0x0417, None, 0x2975),
    "Clamp": (0x0416, None, None),
    "Sign": (0x041C, None, None),
}
OPERATORS = {
    "Less": "op_LessThan", "LessEqual": "op_LessThanOrEqual",
    "Greater": "op_GreaterThan", "GreaterEqual": "op_GreaterThanOrEqual",
    "Equal": "op_Equality", "Different": "op_Inequality",
    "Plus": "op_UnaryPlus", "Negate": "op_UnaryNegation",
}


def target(owner, op):
    if op == "CreateChecked":
        rid = {"Decimal": 0x0421, "Int128": 0x17F6, "UInt128": 0x297F}[owner]
    elif owner == "Int32" and op == "Min":
        rid = 0x16A9
    else:
        rid = BODIES[op][VALUES.index(owner)]
    explicit = (op in CHECK[2:] or op in ("IsCanonical", "IsInteger") or op.endswith("Number") or
                (owner == "UInt128" and op in ("IsNegative", "IsPositive", "Abs", "CopySign", *MAGNITUDE)))
    name = op
    if explicit:
        face = "INumber" if op in ("MaxNumber", "MinNumber", "CopySign") else "INumberBase"
        name = f"System.Numerics.{face}<System.{owner}>.{op}"
    return f"0600{rid:04X}", f"System.{owner}::{name}"


def cases():
    matrix = {owner + name: [(owner, OPERATORS.get(name, name))]
              for name, *_, owners in methods() for owner in owners}
    require(len(matrix) == 89, "wrong operation matrix")
    extra = {
        "Invalid": [("Decimal", "Clamp")],
        "CheckedInt": [("Int32", "Min"), ("UInt128", "CreateChecked")],
        "Direct": [("Decimal", "Max")],
        "Multiple": [("Decimal", "Min"), ("Decimal", "Abs")],
        "Choose": [("Int128", "Max")],
        "Shared": [("Int128", "Min"), ("UInt128", "Min")],
    }
    for owner in VALUES:
        extra["Scope" + owner] = [(owner, "Min"), (owner, "Max")]
        extra["Create" + owner] = [(owner, "CreateChecked"), (owner, "CreateChecked"),
                                   (owner, "MaxNumber"), (owner, "op_Equality")]
    return {**matrix, **{name: extra[name] for name in EXTRA}}


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/ValueInterfaces.dll"
    if not replay:
        source = sample(Path(__file__).with_name("ValueInterfaces.cs.in"))
        built = build(folder / "client", "ValueInterfaces", source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(built == dll, "wrong caller")
        data = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=120)
        (folder / "oracle.tsv").write_bytes(data)
    require(digest(dll) == APP and digest(folder / "oracle.tsv") == ORACLE, "wrong input or SDK")
    answers = {}
    for line in (folder / "oracle.tsv").read_text().splitlines():
        kind, name, *values = line.split("\t")
        require(kind == "Entry" and name not in answers and len(values) == 5, "invalid reference")
        answers[name] = list(map(int, values))
    require(list(answers) == list(cases()), "missing value case")
    return dll, answers


def verify_events(out, dispatch, managed):
    pairs = iter((dispatch[i - 1], r) for i, r in enumerate(dispatch) if r[2] in ("20000", "20001"))
    records = [line.split("\t") for line in managed.read_text().splitlines()]
    roots = iter(r for r in records if r[1] == APP and (len(r) == 8 or r[8] == "enter"))
    visited = Counter()
    for name, calls in cases().items():
        entry = "Entry::" + name
        for x in INPUTS:
            for owner, op in calls:
                call, result = next(pairs)
                token, label = target(owner, op)
                failed = name == "Invalid" or (op == "CreateChecked" and owner == "UInt128" and x < 0)
                constrained = name not in ("Direct", "CheckedInt")
                offset = int(call[1][3:], 16) - (6 if constrained else 0)
                site = f"IL_{offset:04X}"
                operand = "2B" if op == "CreateChecked" else "0A"
                require(call[2] == "28" and call[3].startswith(operand) and call[4] == entry and
                        result == [label, site, "20001" if failed else "20000", token, entry, call[5]],
                        f"wrong dispatch {entry} {label} input={x}")
                expected = [entry, APP, call[5], site, call[3], CORE, token, label]
                require(next(roots) == expected + ([] if owner == "Int32" else ["enter"]), "different root")
                visited[token, label] += 1
                if failed:
                    break
    require(next(pairs, None) is None and next(roots, None) is None and len(visited) == 93 and
            sum(visited.values()) == 574, "wrong physical coverage")
    # Only the test's constructors, bit observers, casts and HResult need
    # the existing adapters. A comparison or extremum cannot be one of them.
    observers = Counter(r[3] for r in dispatch if r[2] == "100C7")
    require(observers == {"00000000": 5, "00000004": 280, "000C002E": 215, "0004002E": 255, "00000009": 80,
                          "00011008": 160, "000C0013": 120, "00011108": 263, "00040013": 195},
            "different value observers")
    require(all(r[2] in ("28", "6F", "73", "20000", "20001", "100C7", "1004A") for r in dispatch),
            "unexpected adapter")
    stack, totals, services, methods = [], Counter(), Counter(), Counter()
    for row in records:
        require(row[5] == CORE, "wrong implementation image")
        if len(row) == 8:
            require(not stack and row[0] == "Entry::CheckedInt" and
                    row[7] in ("System.Math::Min", "System.Int32::Min"), "unexpected scalar edge")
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
    require(not stack and totals == {"enter": 3505, "return": 3474, "throw": 9, "unwind": 31,
                                     "service": 205, "scalar": 10}, "unbalanced trace")
    require(services == {"System.Runtime.CompilerServices.RuntimeHelpers::CreateSpan": 62,
                         "System.Runtime.CompilerServices.Unsafe::Add": 62,
                         "System.Runtime.Intrinsics.X86.Bmi2+X64::get_IsSupported": 62,
                         "System.SR::GetResourceString": 5, "System.SR::Format": 5,
                         "System.ArgumentException::.ctor": 5, "System.OverflowException::.ctor": 4},
            "unexpected services")
    for name, count in (("Decimal+DecCalc::VarDecCmp", 134), ("Decimal+DecCalc::VarDecCmpSub", 67),
                        ("Int128::op_GreaterThanOrEqual", 30), ("UInt128::op_GreaterThanOrEqual", 33),
                        ("Int128::op_LessThanOrEqual", 25), ("UInt128::op_LessThanOrEqual", 35),
                        ("Math::ThrowMinMaxException", 5), ("ThrowHelper::ThrowOverflowException", 4)):
        require(methods["System." + name] == count, f"wrong count for {name}")
    with (out / "observed.tsv").open("w", encoding="ascii", newline="") as stream:
        stream.write("target\tmethod\tcalls\n")
        for (token, label), count in sorted(visited.items()):
            stream.write(f"{token}\t{label}\t{count}\n")
    print("PASS 89 concrete value operators, 574 roots, 3505 managed entries, 9 throws")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    controls = {"CheckedInt", "Direct"}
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
    if args.probe:
        proc = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=240)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(not proc.returncode, "value probe failed")
        print(proc.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field in ("hosts", "runtime", "out"), type=Path)
    check(parser.parse_args())
