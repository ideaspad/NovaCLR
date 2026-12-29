"""Check integer MethodImpl calls on both Priority hosts, Windows x64 .NET 10.0.14.

Pass --hosts DIR --runtime DIR --out NEW. Optionally supply --baseline DIR,
--probe EXE or --replay DIR with the previously built caller, sites and oracle.
Use SDK 10.0.403 when building a fresh reference.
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

NAME = "IntegerOperatorProjection"
APP = "00f652766087e2b7cedb7ae67efd91dd0d38fa9133e845039eb00d49263b2d36"
ORACLE = "15d26cc64f7a105efef136499547b0d0a8d581bcfdbe9729ca8f3f79fde29d48"
SITES = "1589572da68243234dc6d04ce208c01f5d32ba09da93c5e39b6b6d96e7cbec22"
MIX = ("Addition Subtraction Multiply Division Modulus OnesComplement BitwiseAnd ExclusiveOr BitwiseOr "
       "LeftShift UnsignedRightShift ExclusiveOr RightShift BitwiseOr UnaryPlus UnaryNegation "
       "Increment Decrement ExclusiveOr").split()
COMPARE = "GreaterThan GreaterThanOrEqual LessThan LessThanOrEqual Equality Inequality".split()
CHECKED = ["CheckedIncrement", "CheckedDecrement", "CheckedUnaryNegation"]
TYPES = list(NAMES.values())
PREDICATES = {"NarrowPredicates": TYPES[:4], "WidePredicates": TYPES[4:8], "PointerPredicates": TYPES[8:]}
WIDTHS = dict(zip(TYPES, [8, 8, 16, 16, 32, 32, 64, 64, 64, 64]))
OTHER = {
    "Addition": [("Int32", "Addition")],
    "UnsignedAddition": [("UInt32", "Addition")],
    "Owners": [("IntPtr", "Subtraction"), ("UIntPtr", "Subtraction")],
    "Variables": [("Int64", "BitwiseAnd"), ("UInt64", "BitwiseAnd")],
    "Callback": [("Int64", "Modulus")] + [("Int16", op) for op in MIX],
    "FloatControl": [],
    "RemFailure": [("UIntPtr", "Modulus")],
    "SignedFailure": [("Int32", "Modulus")],
    "Narrow": [("SByte", "Division")],
    "Wrapped": [("Int32", "Subtraction")],
    "DivideFailure": [("Int64", "Division")],
}


def fixture(folder, replay):
    dll = folder / f"client/bin/Release/net10.0/{NAME}.dll"
    if not replay:
        source = Path(__file__).with_name(NAME + ".cs.in").read_text(encoding="utf8")
        built = build(folder / "client", NAME, source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(built == dll, "wrong caller")
        oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                                capture_output=True, timeout=120, check=True)
        (folder / "oracle.tsv").write_bytes(oracle.stdout)
        (folder / "sites.tsv").write_bytes(oracle.stderr)
    require(digest(dll) == APP and digest(folder / "oracle.tsv") == ORACLE
            and digest(folder / "sites.tsv") == SITES, "wrong caller, reference or mappings")
    answers, targets = {}, {}
    for row in (folder / "oracle.tsv").read_text().splitlines():
        owner, name, *values = row.split("\t")
        require(owner == "Entry" and name not in answers and len(values) == 5, "invalid reference")
        answers[name] = list(map(int, values))
    require(set(answers) == set(NAMES) | set(PREDICATES) | set(OTHER), "incomplete inputs")
    for row in (folder / "sites.tsv").read_text().splitlines():
        receiver, face, slot, decl, abstract, token, implementation, code = row.split("\t")
        op = slot.removeprefix("op_")
        if op in ("CheckedAddition", "CheckedSubtraction", "CheckedMultiply"):
            continue  # Checked binary operators have their own regression fixture.
        require((receiver, op) not in targets and token != decl and code.endswith("2A")
                and abstract == str(not op.startswith("Checked")) and implementation.endswith(slot),
                f"wrong mapping {receiver} {face} {slot}")
        targets[receiver, op] = token, "System." + receiver + "::" + implementation
    operations = set(MIX + COMPARE + CHECKED)
    require(set(targets) == {(t, op) for t in TYPES for op in operations}
            and len({target[0] for target in targets.values()}) == len(targets), "incomplete mapping")
    return dll, answers, targets


def routes(name, x):
    if name in NAMES:
        for op in MIX:
            yield NAMES[name], op, False
    elif name in PREDICATES:
        for receiver in PREDICATES[name]:
            for op in MIX + COMPARE:
                yield receiver, op, False
            bits = WIDTHS[receiver]
            unsigned = receiver.startswith("U") or receiver == "Byte"
            maximum = (1 << (bits if unsigned else bits - 1)) - 1
            value = x % (1 << bits)
            if not unsigned and value > maximum:
                value -= 1 << bits
            yield receiver, CHECKED[0], value == maximum
            if value != maximum:
                yield receiver, CHECKED[1], False
                yield receiver, CHECKED[2], value != 0 if unsigned else value == -maximum - 1
            for op in COMPARE:
                yield receiver, op, False
    else:
        for receiver, op in OTHER[name]:
            yield receiver, op, name in ("RemFailure", "SignedFailure", "DivideFailure")


def verify_events(out, answers, targets):
    rows = [line.split("\t") for line in (out / "after.dispatch.tsv").read_text().splitlines()]
    events = iter(line.split("\t") for line in (out / "after.managed.tsv").read_text().splitlines())
    pairs = iter((rows[i - 1], row) for i, row in enumerate(rows) if row[2] in ("20000", "20001"))
    controls = [row for row in rows if row[2] == "10119"]
    require(len(controls) == 10 and all(row[4] == "Entry::FloatControl" for row in controls),
            "unexpected legacy operator")
    counts, throws = Counter(), Counter()
    for name in answers:
        entry = "Entry::" + name
        for x in INPUTS:
            for receiver, op, failed in routes(name, x):
                token, target = targets[receiver, op]
                site, actual = next(pairs)
                prefix = f"IL_{int(site[1][3:], 16) - 6:04X}"
                require(site[2] == "28" and site[3].startswith("0A") and site[4] == entry and
                        actual == [target, prefix, "20001" if failed else "20000", token, entry, site[5]],
                        f"wrong target for {name}({x}) {receiver} {op}")
                edge = [entry, APP, site[5], prefix, site[3], CORE, token, target]
                require(next(events) == edge + ["enter"], f"missing physical entry {target}")
                if failed:
                    # The failing opcode can be the narrow conversion after a checked add,
                    # or a checked opcode after widening a 32-bit constant to I8/native.
                    later = WIDTHS[receiver] < 32 or receiver == "UInt64" or (
                        receiver == "UIntPtr" and op == "CheckedUnaryNegation")
                    at = "IL_0003" if later else "IL_0002"
                    require(next(events) == [entry, CORE, token, at, "00000000", CORE, token, target, "throw"],
                            f"wrong throw origin {target}")
                    throws[receiver, op] += 1
                require(next(events) == edge + ["unwind" if failed else "return"], f"wrong exit {target}")
                counts[receiver, op] += 1
    require(next(pairs, None) is None and next(events, None) is None and set(counts) == set(targets)
            and sum(counts.values()) == 2789 and sum(throws.values()) == 35, "incomplete operator coverage")
    with (out / "observed.tsv").open("x", encoding="utf8", newline="") as stream:
        stream.write("receiver\toperator\tmethod\tcalls\tthrows\n")
        for key in sorted(counts):
            stream.write(f"{key[0]}\t{key[1]}\t{targets[key][0]}\t{counts[key]}\t{throws[key]}\n")
    print("PASS 250 MethodImpl targets, 2789 calls, 35 throws, 10 floating controls")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers, targets = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        if hosts is None:
            continue
        result, _, _ = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            refused = label == "before" and name not in ("Signed32", "Addition", "FloatControl", "SignedFailure")
            for x, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                wanted = (sentinel, 5) if refused else (expected, 0)
                require(result[name, x] == wanted, f"{label} {name} input={x}")
        if label == "before":
            require(not (out / "before.managed.tsv").read_bytes(), "unexpected managed predecessor")
        print("PASS", label, len(result), "rows", Counter(row[1] for row in result.values()))
    verify_events(out, answers, targets)
    if args.probe:
        proc = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=300)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(not proc.returncode and b"System.DivideByZeroException" in proc.stdout and
                b"origin=0x06002A0D IL_0002" in proc.stdout and b"System.OverflowException" in proc.stdout and
                b"origin=0x060016A1 IL_0002" in proc.stdout and b"external call limit" in proc.stdout,
                "operator probe or exception origin failed")
        print(proc.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field in ("hosts", "runtime", "out"), type=Path)
    check(parser.parse_args())
