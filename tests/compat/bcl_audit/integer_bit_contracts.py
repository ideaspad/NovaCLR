"""Replay constrained integer bit and comparison calls on the two Windows x64 hosts.

Use --hosts DIR --runtime FX --out NEW. Supply --baseline DIR for the Z346
predecessor, --probe EXE for invalid bindings and --replay DIR to reuse a caller.
Build fresh references with .NET SDK 10.0.403 and CoreCLR 10.0.14.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from native_integer_order import NAMES
from scalar_cases import framework

NAME = "IntegerBitContracts"
APP = "2309ceca8bd082fbaebbd3a4cacb69ffd4e54a73bebb70f27433aa8daaf9ea5a"
ORACLE = "bfaa0a8985594fc9fdd417b00a908ea49771b158558895a8e70433141131f00a"
SITES = "0af9ebe1209fc22ee912bf37844806f10b024330127e501688cf80a5afc3968e"
TYPES = [*NAMES.values(), "Char"]
BITS = "RotateLeft RotateRight op_ExclusiveOr get_AllBitsSet op_ExclusiveOr".split()
PREDICATES = ("IsCanonical IsComplexNumber IsEvenInteger IsFinite IsImaginaryNumber IsInfinity "
              "IsInteger IsNaN IsNegative IsNegativeInfinity IsNormal IsOddInteger IsPositive "
              "IsPositiveInfinity IsRealNumber IsSubnormal IsZero").split()
WINDOW = ("op_OnesComplement op_BitwiseAnd op_LeftShift op_ExclusiveOr op_UnsignedRightShift "
          "op_RightShift op_BitwiseOr op_ExclusiveOr op_LessThan op_Addition").split()
COMPARE = ("op_GreaterThan op_GreaterThanOrEqual op_LessThan op_LessThanOrEqual "
           "op_Equality op_Inequality").split()
GROUPS = {
    "Bits": BITS, "Classify": PREDICATES,
    "Magnitude": ("MaxMagnitude MinMagnitude MultiplyAddEstimate MaxMagnitudeNumber op_ExclusiveOr "
                  "MinMagnitudeNumber op_LeftShift op_ExclusiveOr").split(),
    "Identities": ("get_MaxValue op_BitwiseOr get_MinValue op_ExclusiveOr get_One get_Radix "
                   "op_LeftShift op_ExclusiveOr get_Zero op_ExclusiveOr get_AdditiveIdentity "
                   "op_ExclusiveOr get_MultiplicativeIdentity op_ExclusiveOr").split(),
    "Power": ["IsPow2"], "Pop": ["PopCount"],
}
CASES = {group + t: (t, ops) for group, ops in GROUPS.items() for t in TYPES}
CASES.update({
    "WordScope": ("UInt16", ["RotateRight"]), "OtherScope": ("UInt32", ["PopCount"]),
    "ByteBounds": ("Byte", BITS + ["PopCount"] + PREDICATES),
    "ByteWindow": ("Byte", ["get_Item"] * 4 + BITS + ["get_Item"] * 3 +
                   WINDOW + ["get_Item"] * 2 + ["PopCount", "get_Item"] + PREDICATES),
    "FloatControls": ("", []),
})
WORD = {"CharacterOps": "Char", "UnsignedWordOps": "UInt16"}
DEFAULT = ("06003220", "System.Numerics.IDivisionOperators`3::op_CheckedDivision")
SPAN = ("06001E79", "System.Span`1::get_Item")


def fixture(folder, replay):
    dll = folder / f"client/bin/Release/net10.0/{NAME}.dll"
    if not replay:
        source = Path(__file__).with_name(NAME + ".cs.in").read_text(encoding="utf8")
        built = build(folder / "client", NAME, source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(built == dll, "wrong caller")
        proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                              capture_output=True, timeout=120, check=True)
        (folder / "oracle.tsv").write_bytes(proc.stdout)
        (folder / "sites.tsv").write_bytes(proc.stderr)
    require(digest(dll) == APP and digest(folder / "oracle.tsv") == ORACLE and
            digest(folder / "sites.tsv") == SITES, "wrong caller or runtime mapping")
    answers, targets = {}, {}
    for row in (folder / "oracle.tsv").read_text().splitlines():
        owner, name, *values = row.split("\t")
        require(owner == "Entry" and name not in answers and len(values) == 5, "bad reference")
        answers[name] = list(map(int, values))
    require(set(answers) == set(CASES) | set(WORD) | {"NegativeOnes"}, "missing caller")
    for row in (folder / "sites.tsv").read_text().splitlines():
        receiver, face, op, slot, abstract, token, impl = row.split("\t")
        if op not in OPS:
            continue
        require((receiver, op) not in targets and slot != token and impl.endswith(op),
                f"wrong mapping {receiver} {face} {op}")
        targets[receiver, op] = token, f"System.{receiver}::{impl}"
    return dll, answers, targets


def routes(name, value):
    if name == "NegativeOnes":
        for receiver in TYPES[:-1:2]:
            yield receiver, "get_NegativeOne", False
            yield receiver, "op_ExclusiveOr", False
    elif name in WORD:
        receiver = WORD[name]
        for op in WINDOW + COMPARE:
            yield receiver, op, False
        overflow = (value & 65535) + 13 > 65535
        yield receiver, "op_CheckedAddition", overflow
        yield receiver, "op_OnesComplement" if overflow else "op_CheckedDivision", False
    else:
        receiver, ops = CASES[name]
        for op in ops:
            yield receiver, op, False


OPS = {op for name in [*CASES, *WORD, "NegativeOnes"] for x in INPUTS for _, op, _ in routes(name, x)}
OPS.add("op_Division")


def check_events(out, answers, targets):
    rows = [line.split("\t") for line in (out / "after.dispatch.tsv").read_text().splitlines()]
    records = [line.split("\t") for line in (out / "after.managed.tsv").read_text().splitlines()]
    pairs = iter((rows[i - 1], row) for i, row in enumerate(rows) if row[2] in ("20000", "20001"))
    controls = [row for row in rows if row[2] == "10119"]
    require(len(controls) == 90 and all(row[4] == "Entry::FloatControls" for row in controls),
            "unexpected legacy target")
    roots = iter(row for row in records if row[1] == APP and row[8] == "enter")
    counts = Counter()
    for name in answers:
        entry = "Entry::" + name
        for x in INPUTS:
            for receiver, op, failed in routes(name, x):
                site, result = next(pairs)
                if op == "get_Item":
                    token, label = SPAN
                elif op == "op_CheckedDivision":
                    token, label = DEFAULT
                else:
                    token, label = targets[receiver, op]
                    counts[receiver, op] += 1
                prefix = site[1] if op == "get_Item" else f"IL_{int(site[1][3:], 16) - 6:04X}"
                require(site[2] == "28" and site[3].startswith("0A") and site[4] == entry and
                        result == [label, prefix, "20001" if failed else "20000", token, entry, site[5]],
                        f"bad binding {name}({x}) {receiver} {op}")
                require(next(roots) == [entry, APP, site[5], prefix, site[3], CORE, token, label, "enter"],
                        f"wrong root {label}")
    require(next(pairs, None) is None and next(roots, None) is None, "unexpected root")
    added = {key: count for key, count in counts.items() if not key[1].startswith("op_")}
    require(len(counts) == 442 and sum(counts.values()) == 3044 and
            len(added) == 379 and sum(added.values()) == 2115, "incomplete projection")
    with (out / "observed.tsv").open("x", encoding="utf8", newline="") as stream:
        stream.write("type\tmember\tmethod\tcalls\n")
        for key in sorted(counts):
            stream.write(f"{key[0]}\t{key[1]}\t{targets[key][0]}\t{counts[key]}\n")

    # Inspect nested original methods and the two existing VM boundaries
    # separately. The checked division default must retain the Char/U2 split.
    stack, services, totals = [], Counter(), Counter()
    for row in records:
        entry, source, caller, at, operand, image, token, label, event = row
        require(image == CORE, "foreign physical image")
        totals[event] += 1
        if event == "enter":
            if stack:
                require(source == CORE and caller == stack[-1][6] and entry == stack[-1][0], "wrong caller")
                if caller == DEFAULT[0]:
                    receiver = WORD[entry.split("::")[1]]
                    require((token, label) == targets[receiver, "op_Division"], "wrong nested division")
            else:
                require(source == APP, "missing application frame")
            stack.append(row[:8])
        elif event in ("return", "unwind"):
            require(stack.pop() == row[:8], "unbalanced return")
        elif event == "throw":
            require(at == "IL_0003" and token == caller == stack[-1][6] and
                    label.endswith(".op_CheckedAddition"), "wrong throw origin")
        else:
            require(event == "service" and source == CORE and caller == stack[-1][6], "unknown service")
            services[label] += 1
    require(not stack and totals == {"enter": 3686, "return": 3682, "throw": 4, "unwind": 4, "service": 120},
            "unexpected managed totals")
    require(services == {"System.Runtime.Intrinsics.X86.Popcnt::get_IsSupported": 50,
                         "System.Runtime.Intrinsics.X86.Popcnt+X64::get_IsSupported": 20,
                         "System.Runtime.CompilerServices.Unsafe::Add": 50}, "wrong VM boundary")
    print("PASS 379 non-operator MethodImpl targets, 2115 calls, 3686 managed entries, 4 checked throws")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers, targets = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    old = {group + "Int32" for group in GROUPS} | {"FloatControls", "UnsignedWordOps"}
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        if not hosts:
            continue
        result, _, _ = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            for x, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                wanted = (sentinel, 5) if label == "before" and name not in old else (expected, 0)
                require(result[name, x] == wanted, f"{label} {name} input={x}")
        print("PASS", label, len(result), "rows", Counter(row[1] for row in result.values()))
    check_events(out, answers, targets)
    if args.probe:
        proc = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=300)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(not proc.returncode and b"PASS 40 rejected plans" in proc.stdout, "operator probe")
        print(proc.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field in ("hosts", "runtime", "out"), type=Path)
    check(parser.parse_args())
