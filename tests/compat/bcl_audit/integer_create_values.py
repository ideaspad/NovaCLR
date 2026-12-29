"""Compare integer creation via INumberBase<T> on both Windows x64 hosts.

Run with --hosts DIR --runtime FX --out NEW. Graph checks use
bcl_integer_create_values_probe.exe in DIR when built. Pass --probe EXE to
require a specific probe, --baseline DIR to pin predecessor behavior,
or --replay DIR to reuse the SDK 10.0.403 / .NET 10.0.14 reference.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, INPUTS, digest, invoke
from decimal_create_integer import KINDS
from external_cases import build
from migration import require
from scalar_cases import framework


APP = "8b713c2ed8e9db6dffdbec7860237a3a30347add6129c604ac5493f195952dd3"
ORACLE = "8aa1eafa7e8a6c6da432156537477af45bb27cab6d4bc49427aff146631fe724"

DEST = ("Decimal", "Int128", "UInt128")
OPS = ("Checked", "Saturating", "Truncating")
SOURCES = {k: v for k, v in KINDS.items() if not k.startswith("High")}


def sample(source):
    roots, rows = [], []
    for dst in DEST:
        for mode in OPS:
            for src, (alias, expr) in SOURCES.items():
                name = dst + mode + src
                types = f"{dst}, {alias}" if mode == "Saturating" else f"{alias}, {dst}"
                arg = f"unchecked(({alias})({expr}))"
                call = f"var value = {mode}<{types}>({arg});"
                if dst == "Decimal":
                    body = ("var bits = decimal.GetBits(value); "
                            "return bits[0] + bits[1] * 3 + bits[2] * 5 + bits[3] * 7;")
                else:
                    body = ("return (int)value + (int)(value >> 32) * 3 + "
                            "(int)(value >> 64) * 5 + (int)(value >> 96) * 7;")
                body = call + " " + body
                if dst == "UInt128" and mode == "Checked":
                    body = "try { " + body + " } catch (OverflowException e) { return e.HResult ^ x; }"
                roots.append(f"public static int {name}(int x) {{ {body} }}")
                rows.append(f"Row(nameof({name}), {name});")
    return (source.read_text(encoding="utf8").replace("/*ROOTS*/", "\n    ".join(roots))
            .replace("/*ROWS*/", "\n        ".join(rows)))


# First MethodDef in each consecutive triplet in the pinned CoreLib image.
BODIES = {"Decimal": 0x421, "Int128": 0x17F6, "UInt128": 0x297F}
SPECIAL = {
    "OwnerInt": ("Int128", "Checked"),
    "OwnerDecimal": ("Decimal", "Checked"),
    "OwnerUInt": ("UInt128", "Saturating"),
    "Literal": ("Decimal", "Truncating"),
    "SignExtension": ("Int128", "Checked"),
    "DecimalFlags": ("Decimal", "Checked"),
    "HighWord": ("UInt128", "Checked"),
    "Truncated": ("UInt128", "Truncating"),
    "Saturated": ("UInt128", "Saturating"),
    "Recover": ("UInt128", "Checked"),
    "Primitive": ("Int64", "Checked"),
    "Direct": ("Int128", "Truncating"),
    "HalfControl": ("Half", "Saturating"),
}


def cases():
    matrix = {d + m + s: (d, m) for d in DEST for m in OPS for s in SOURCES}
    return {**matrix, **SPECIAL}


def routes(name, dst, mode, x):
    if name == "HalfControl":
        yield "06001522", "System.Half::CreateSaturating", False, True
        yield "060014B3", "System.Half::op_Explicit", False, False
        return
    if name == "Primitive":
        yield "06001742", "System.Int64::CreateChecked", False, True
        return
    negative = x < 0
    if name.startswith("UInt128Checked"):
        src = name.removeprefix("UInt128Checked")
        if src in ("SByte", "Int16"):
            negative = x in (-1, 2147483647)
        elif src not in ("Int32", "Int64", "IntPtr"):
            negative = False
    failed = dst == "UInt128" and mode == "Checked" and name != "HighWord" and negative
    token = f"0600{BODIES[dst] + OPS.index(mode):04X}"
    yield token, f"System.{dst}::Create{mode}", failed, name != "Direct"
    if name == "Recover" and failed:
        yield "06000421", "System.Decimal::CreateChecked", False, True


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/IntegerCreateValues.dll"
    if not replay:
        source = sample(Path(__file__).with_name("IntegerCreateValues.cs.in"))
        built = build(folder / "client", "IntegerCreateValues", source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(built == dll, "wrong caller")
        data = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=120)
        (folder / "oracle.tsv").write_bytes(data)
    require(digest(dll) == APP and digest(folder / "oracle.tsv") == ORACLE, "wrong input or SDK")
    answers = {}
    for line in (folder / "oracle.tsv").read_text().splitlines():
        kind, name, *values = line.split("\t")
        require(kind == "Entry" and name not in answers and len(values) == 5, "invalid reference")
        answers[name] = list(map(int, values))
    require(list(answers) == list(cases()), "missing conversion case")
    return dll, answers


def verify_events(out, dispatch, managed):
    pairs = iter((dispatch[i - 1], row) for i, row in enumerate(dispatch) if row[2] in ("20000", "20001"))
    records = [line.split("\t") for line in managed.read_text().splitlines()]
    roots = iter(r for r in records if r[1] == APP and r[8] == "enter")
    visited = Counter()
    for name, (dst, mode) in cases().items():
        entry = "Entry::" + name
        for x in INPUTS:
            for token, label, failed, constrained in routes(name, dst, mode, x):
                call, result = next(pairs)
                offset = int(call[1][3:], 16) - (6 if constrained else 0)
                site = f"IL_{offset:04X}"
                operand = "0A" if label == "System.Half::op_Explicit" else "2B"
                require(call[2] == "28" and call[3].startswith(operand) and call[4] == entry and
                        result == [label, site, "20001" if failed else "20000", token, entry, call[5]],
                        f"wrong dispatch {entry} {label} input={x}")
                expected = [entry, APP, call[5], site, call[3], CORE, token, label, "enter"]
                require(next(roots) == expected, "different physical root")
                visited[token, label, constrained] += 1
    require(next(pairs, None) is None and next(roots, None) is None and
            sum(visited.values()) == 567, "wrong physical coverage")
    # The observations are GetBits, shifts/casts of the resulting values and HResult.
    # No Create* implementation may be substituted by a dispatch adapter.
    observers = Counter(r[3] for r in dispatch if r[2] == "100C7")
    require(observers == {"00000009": 182, "00011008": 675, "000C0013": 500,
                          "00011108": 643, "00040013": 475}, "different value observers")
    require(all(r[2] in ("28", "6F", "20000", "20001", "100C7", "1004A") for r in dispatch),
            "unexpected adapter")
    stack, totals, services, methods = [], Counter(), Counter(), Counter()
    for row in records:
        require(row[5] == CORE, "wrong implementation image")
        require(len(row) == 9, "missing managed event")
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
    require(not stack and totals == {"enter": 18406, "return": 18358, "throw": 12, "unwind": 48,
                                     "service": 67}, "unbalanced trace")
    require(services == {"System.Runtime.CompilerServices.Unsafe::BitCast": 55,
                         "System.OverflowException::.ctor": 12}, "unexpected services")
    require([methods[f"System.{dst}::.ctor"] for dst in DEST] == [182, 180, 178], "wrong value constructors")
    with (out / "observed.tsv").open("w", encoding="ascii", newline="") as stream:
        stream.write("target\tmethod\tconstrained\tcalls\n")
        for (token, label, constrained), count in sorted(visited.items()):
            stream.write(f"{token}\t{label}\t{int(constrained)}\t{count}\n")
    print("PASS 99 source/mode/destination combinations, 567 roots, 18406 managed entries, 12 throws")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    controls = {"Primitive", "HalfControl"}
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        if not hosts:
            continue
        result, dispatch, managed = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            for value, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                rejected = label == "before" and name not in controls
                wanted = (sentinel, 3 if name == "Direct" else 5) if rejected else (expected, 0)
                require(result[name, value] == wanted, f"{label} {name} input={value}")
        print("PASS", label, len(result), "rows", Counter(item[1] for item in result.values()))
        if label == "after":
            verify_events(out, dispatch, managed)
    probe = args.probe or args.hosts / "bcl_integer_create_values_probe.exe"
    if args.probe is not None or probe.is_file():
        proc = subprocess.run([probe.resolve(), dll, *deps], capture_output=True, timeout=240)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(not proc.returncode, "creation probe failed")
        print(proc.stdout.decode().strip())
    else:
        print(f"SKIP graph checks, missing {probe}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field in ("hosts", "runtime", "out"), type=Path)
    check(parser.parse_args())
