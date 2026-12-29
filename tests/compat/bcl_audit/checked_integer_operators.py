"""Replay the four checked integer contracts and compare physical calls and exceptions on both hosts.

Use --baseline, --hosts, --runtime and --out. Pass --probe for the C++ checks and --replay
to use the reference files from a previous invocation with SDK 10.0.403 and CoreCLR 10.0.14.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, INPUTS, digest, invoke
from external_cases import build
from migration import require
from native_integer_order import NAMES
from native_order_records import NativeSite
from number_order_records import line
from scalar_cases import framework

APP = "a8e2e78524db08664fb3875c9ce2b23dd2954af7db336377c9e6686121f49013"
SITES = "347e7c051515c9f947ea3137a14e534264a2ef7f389bf4d18a9d4478dd36cc0b"
ORACLE = "1240027119c2c25b44234ac0d93d467a4d095ef7fe35fafb34d4e621079e56ee"
# Declaration, MemberRef inside the checked default, corresponding abstract slot.
SLOTS = {
    "Addition": ("060031F8", "0A001044", "060031F7"),
    "Subtraction": ("060032AE", "0A001078", "060032AD"),
    "Multiply": ("0600326D", "0A001068", "0600326C"),
    "Division": ("06003220", "0A001057", "0600321F"),
}
DIVIDE = "System.Numerics.IDivisionOperators`3::op_CheckedDivision"
EVALUATE = tuple(NativeSite("Entry::Evaluate", "06000001", f"IL_{2 + 12 * i:04X}", f"0A{13 + i:06X}", op)
                 for i, op in enumerate(SLOTS))
QUOTIENT = NativeSite("Entry::Quotient", "06000002", "IL_0002", "0A000010", "Division")
RIGHT = NativeSite("Entry::Right", "06000003", "IL_0002", "0A000011", "Addition")
OWNER = NativeSite("Bound`1::Divide", "06000020", "IL_0002", "0A00004D", "Division")

# First throwing instruction for the five fixed inputs. A, S, M and D are
# the four checked operations. A dash means that every call returned.
FAILURES = {
    "Signed8": "-----", "Unsigned8": "--A-A", "Signed16": "-----", "Unsigned16": "--A-A",
    "Signed32": "---MA", "Unsigned32": "--AMM", "Signed64": "---MM", "Unsigned64": "--AMM",
    "SignedPointer": "---MM", "UnsignedPointer": "--MMM", "NarrowFailure": "SSASA",
    "Callback": "---MM", "Zero": "DDDDD",
}


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/CheckedIntegerOperators.dll"
    if not replay:
        source = Path(__file__).with_name("CheckedIntegerOperators.cs.in").read_text(encoding="utf8")
        actual = build(folder / "client", "CheckedIntegerOperators", source, "<OutputType>Exe</OutputType>" + PROJECT)
        require(actual == dll, "wrong caller")
        proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                              capture_output=True, check=True, timeout=120)
        (folder / "oracle.tsv").write_bytes(proc.stdout)
        (folder / "sites.tsv").write_bytes(proc.stderr)
    require(digest(dll) == APP and digest(folder / "oracle.tsv") == ORACLE and digest(folder / "sites.tsv") == SITES,
            "wrong caller or reference")
    answers = {}
    for record in (folder / "oracle.tsv").read_text().splitlines():
        owner, name, *values = record.split("\t")
        require(owner == "Entry" and name not in answers and len(values) == 5, "wrong input")
        answers[name] = list(map(int, values))
    targets = {}
    for row in (folder / "sites.tsv").read_text().splitlines():
        full, name, slot, actual, ref, abstract, token, physical, code = row.split("\t")
        require((slot, ref, abstract) == SLOTS[name] and full.startswith("System.") and
                actual == (slot if name == "Division" else token) and physical.endswith(
                    ".op_Division" if name == "Division" else ".op_Checked" + name), "wrong physical implementation")
        targets[full[7:], name] = (token, full + "::" + physical, code)
    require(set(targets) == {(t, op) for t in NAMES.values() for op in SLOTS} and
            len({record[0] for record in targets.values()}) == 40, "missing or ambiguous implementation")
    return dll, answers, targets


def routes(name, index):
    if name == "Combined":
        for item in NAMES:
            yield from routes(item, index)
    elif name == "Scope":
        for receiver in ("Int64", "UInt64"):
            yield RIGHT, receiver, False
    elif name == "Owners":
        for receiver in ("IntPtr", "UIntPtr"):
            yield OWNER, receiver, False
    elif name in ("DivideFailure", "SignedFailure", "NarrowQuotient"):
        receiver = {"DivideFailure": "UIntPtr", "SignedFailure": "Int32", "NarrowQuotient": "SByte"}[name]
        yield QUOTIENT, receiver, name != "NarrowQuotient"
    elif name != "FloatControl":
        if name == "Callback":
            yield QUOTIENT, "Int64", False
        receiver = NAMES.get(name) or {"Zero": "Int64", "NarrowFailure": "Byte", "Callback": "Int16"}[name]
        for site in EVALUATE:
            failed = FAILURES[name][index] == site.operation[0]
            yield site, receiver, failed
            if failed:
                break


def verify_events(out, answers, targets):
    trace = (out / "after.dispatch.tsv").read_bytes().splitlines(keepends=True)
    expected, start = [], 0
    totals, counts, throws = Counter(), Counter(), Counter()
    for name in answers:
        entry = "Entry::" + name
        for index in range(len(INPUTS)):
            for site, receiver, failed in routes(name, index):
                op = site.operation
                slot, ref, _ = SLOTS[op]
                token, physical, code = targets[receiver, op]
                nested = op == "Division"
                label, root = (DIVIDE, slot) if nested else (physical, token)
                where = trace.index(site.call(entry), start)
                require(trace[where + 1] == line(label, site.at, "20001" if failed else "20000", root,
                                                  entry, site.token), "wrong constrained binding")
                start = where + 2
                parent = (entry, APP, site.token, site.at, site.member, CORE, root, label)
                child = (entry, CORE, slot, "IL_0002", ref, CORE, token, physical)
                expected.append(line(*parent, "enter"))
                if nested:
                    expected.append(line(*child, "enter"))
                if failed:
                    # Narrow checked conversions can fail one instruction later.
                    at = "IL_0003" if not nested and len(code) == 10 else "IL_0002"
                    expected.append(line(entry, CORE, token, at, "00000000", CORE, token, physical, "throw"))
                    throws[receiver, op] += 1
                event = "unwind" if failed else "return"
                if nested:
                    expected.append(line(*child, event))
                expected.append(line(*parent, event))
                totals[op] += 1
                counts[receiver, op] += 1
    require(totals == {"Addition": 125, "Subtraction": 99, "Multiply": 96, "Division": 100} and
            sum(throws.values()) == 60 and set(counts) == set(targets), "wrong physical totals")
    require(len(trace) == 1230 and len(expected) == 1100 and
            (out / "after.managed.tsv").read_bytes() == b"".join(expected), "wrong physical event or order")
    require(sum(b"\t10119\t" in row for row in trace) == 40 and
            digest(out / "after.dispatch.tsv") == "163c054c32c2d4baafb8b488545cc5b2a110b390396c1f7ef2d2d499c63da08f",
            "changed adapter or dispatch")
    with (out / "observed.tsv").open("x", encoding="utf8", newline="") as stream:
        stream.write("receiver\toperator\tdeclaration\tdefault_entries\tconcrete\tcalls\tthrows\n")
        for (receiver, op), count in sorted(counts.items()):
            default = count if op == "Division" else 0
            stream.write(f"{receiver}\t{op}\t{SLOTS[op][0]}\t{default}\t{targets[receiver, op][0]}\t{count}\t"
                         f"{throws[receiver, op]}\n")
    print("PASS 320 direct, 100 defaults and 100 nested, 40 implementations, 60 throws, 40 floating controls")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers, targets = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        result, _, _ = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            refused = label == "before" and name not in ("FloatControl", "Signed32", "SignedFailure")
            for value, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                wanted = (sentinel, 5) if refused else (expected, 0)
                require(result[name, value] == wanted, f"{label} {name} input={value}")
        print("PASS", label, len(result), "rows", Counter(row[1] for row in result.values()))
    require(not (out / "before.managed.tsv").read_bytes() and
            digest(out / "before.dispatch.tsv") == "ae6d44356ffdc21b820687c240ab02967913d75ff266addea53d313b06354456",
            "wrong predecessor")
    verify_events(out, answers, targets)
    if args.probe:
        result = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=300)
        (out / "probe.log").write_bytes(result.stdout + result.stderr)
        require(not result.returncode and b"System.DivideByZeroException" in result.stdout and
                b"origin=0x06002A08 IL_0002" in result.stdout and b"System.OverflowException" in result.stdout and
                b"origin=0x0600169A IL_0002" in result.stdout, "operator probe or exception origin failed")
        print(result.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field not in ("probe", "replay"), type=Path)
    check(parser.parse_args())
