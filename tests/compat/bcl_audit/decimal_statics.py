"""Compare .NET 10.0.14 Decimal static interface calls with both x64 hosts.

Put DecimalStatics.cs beside this script. Use --hosts DIR --runtime FX --out NEW,
optionally --baseline PREV --probe EXE --replay FIXTURE.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


APP = "5c831e82e7c7a937f1a1bc7e1754b6df2fceca37c812cf73b55f6ab49f058b58"
ORACLE = "077206682135f3dd4e8b81ab6787b4f760c47079a51a0d0332375260974b5a8f"
# Exact CoreLib bodies selected through the declaration's MethodImpl.
METHODS = {
    "IsZero": ("06000434", "INumberBase", "IsZero"),
    "IsNormal": ("0600042E", "INumberBase", "IsNormal"),
    "Zero": ("0600041F", "INumberBase", "get_Zero"),
    "One": ("0600041D", "INumberBase", "get_One"),
    "Negative": ("06000444", "ISignedNumber", "get_NegativeOne"),
    "Additive": ("06000405", "IAdditiveIdentity", "get_AdditiveIdentity"),
    "Product": ("06000415", "IMultiplicativeIdentity", "get_MultiplicativeIdentity"),
    "Min": ("06000413", "IMinMaxValue", "get_MinValue"),
    "Max": ("06000414", "IMinMaxValue", "get_MaxValue"),
}
CASES = {key: (key,) for key in METHODS}
CASES["Chain"] = ("Zero", "IsZero", "One", "IsNormal", "Negative")


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/DecimalStatics.dll"
    oracle = folder / "oracle.tsv"
    if not replay:
        source = Path(__file__).with_name("DecimalStatics.cs").read_text(encoding="utf8")
        built = build(folder / "client", "DecimalStatics", source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(built == dll, "unexpected caller path")
        oracle.write_bytes(subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=120))
    require(digest(dll) == APP and digest(oracle) == ORACLE, "caller or reference drift")
    answers = {}
    for line in oracle.read_text().splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in answers and len(values) == len(INPUTS), "incorrect sample")
        answers[name] = list(map(int, values))
    require(list(answers) == list(CASES), "unexpected caller inventory")
    return dll, answers


def events(dispatch, managed):
    # Constructor inputs and GetBits are the two observers in the application.
    adapters = Counter(row[3] for row in dispatch if row[2] == "100C7")
    require(adapters == {"00000004": 10, "00000009": 40}, "unexpected adapter")
    require(all(row[2] in ("28", "73", "100C7", "20000") for row in dispatch), "unexpected path")
    pairs = iter((dispatch[i - 1], row) for i, row in enumerate(dispatch) if row[2] == "20000")
    rows = [line.split("\t") for line in managed.read_text().splitlines()]
    roots = iter(row for row in rows if row[1] == APP and row[-1] == "enter")
    for name, calls in CASES.items():
        for value in INPUTS:
            for key in calls:
                token, slot, method = METHODS[key]
                arg = "System.Decimal,System.Decimal" if slot.endswith("Identity") else "System.Decimal"
                label = f"System.Decimal::System.Numerics.{slot}<{arg}>.{method}"
                entry = "Entry::" + name
                call, returned = next(pairs)
                site = f"IL_{int(call[1][3:], 16) - 6:04X}"
                require(call[2] == "28" and call[3].startswith("0A") and call[4] == entry and
                        returned == [label, site, "20000", token, entry, call[5]], f"{name}({value}) {method}")
                require(next(roots) == [entry, APP, call[5], site, call[3], CORE, token, label, "enter"],
                        "wrong constrained target")
    require(next(pairs, None) is None and next(roots, None) is None, "extra root")

    stack, calls, ctors = [], Counter(), []
    for row in rows:
        require(len(row) == 9 and row[5] == CORE, "not a managed CoreLib frame")
        if row[-1] == "return":
            require(stack and stack.pop() == row[:-1], "unpaired return")
            continue
        require(row[-1] == "enter" and ((row[1] == APP and not stack) or
                (stack and row[1] == CORE and row[2] == stack[-1][6])), "unexpected child or service")
        if row[6] == "06000451":
            require(row[2:5] == ["06000434", "IL_0001", "04000224"] and row[7] == "System.Decimal::.cctor",
                    "wrong first field access")
        if row[2] == "06000451":
            require(row[4] == row[6] and row[7] == "System.Decimal::.ctor", "incorrect initialization target")
            ctors.append(row[6])
        stack.append(row[:-1])
        calls[row[6]] += 1
    require(not stack and ctors == ["06000388"] * 3 + ["06000395"] * 2 + ["06000388"] * 3,
            "unbalanced frames or wrong .cctor traversal")
    expected = Counter(METHODS[key][0] for keys in CASES.values() for key in keys for _ in INPUTS)
    expected.update({"06000451": 1, "06000388": 6, "06000395": 12, "06000CB5": 12, "0600165A": 12,
                     "060003EF": 10, "060003F0": 10, "06000473": 20, "0600044E": 40, "0600044B": 40})
    require(calls == expected, f"wrong graph {calls}")
    print("PASS 9 closed methods, 70 constrained calls, 233 managed entries, one .cctor")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    dll, answers = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        if not hosts:
            continue
        result, dispatch, managed = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            for x, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                wanted = (sentinel, 5) if label == "before" else (expected, 0)
                require(result[name, x] == wanted, f"{label} {name}({x})")
        print("PASS", label, len(result), "rows", Counter(item[1] for item in result.values()))
        if label == "after":
            events(dispatch, managed)
    if args.probe:
        proc = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=240)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(not proc.returncode, "static graph probe failed")
        print(proc.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field in ("hosts", "runtime", "out"), type=Path)
    check(parser.parse_args())
