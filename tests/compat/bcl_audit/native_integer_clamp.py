"""Check ten integer INumber<T>.ClampNative closures and their normal and exceptional graphs.

Use --baseline, --hosts, --runtime and --out. Pass --probe for the linked C++ verifier and
--replay to reuse the pinned SDK 10.0.403 caller and .NET 10.0.14 oracle from a prior run.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, INPUTS, digest, invoke
from external_cases import build
from migration import require
from native_integer_order import NAMES
from native_order_records import COMPARISONS, NativeSite, NUMBER
from number_order_records import DEFAULTS, line
from scalar_cases import framework

APP = "155eed4ee93eae6fb080ac67e46c45e23a9f73513f673a4d837c547c30c1a002"
SITES = "b1ed73259d903a281d3717a49384bc2453314c5ab2f47b1360d15d1ad797af28"
ORACLE = "4bf235c185900de955a47fe3804802ee1be0fb7951d0c8661c35aaac19654b3f"
CLAMP = "0600326F"
THROW = "06000693"
LABEL = NUMBER + "::ClampNative"
RANGE = NativeSite("Entry::Range", "06000001", "IL_0003", "0A00000D", "ClampNative")
RIGHT = NativeSite("Entry::Right", "06000002", "IL_0003", "0A00000E", "ClampNative")
OWNER = NativeSite("Bound`1::Low", "0600001F", "IL_0003", "0A00004C", "ClampNative")
NESTED = (("MaxNative", "IL_0018", "0A00106B"), ("MinNative", "IL_0024", "0A00106C"))
CONTROLS = ("FloatControl", "DirectFloat")


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/NativeIntegerClamp.dll"
    if not replay:
        source = Path(__file__).with_name("NativeIntegerClamp.cs.in").read_text(encoding="utf8")
        actual = build(folder / "client", "NativeIntegerClamp", source, "<OutputType>Exe</OutputType>" + PROJECT)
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
    targets, defaults = {}, set()
    for row in (folder / "sites.tsv").read_text().splitlines():
        receiver, op, slot, *fields = row.split("\t")
        if op == "ClampNative":
            helper, code = fields
            require(slot == CLAMP and helper == THROW and len(code) == 96, "wrong default or helper")
            defaults.add(receiver[7:])
            continue
        ref, abstract, predicate, child, name, code = fields
        require(slot == DEFAULTS[op] and (ref, abstract, predicate) == COMPARISONS[op][1:4] and
                receiver.startswith("System.") and name.endswith("." + predicate), "wrong comparison shape")
        targets[receiver[7:], op] = child, receiver + "::" + name
    require(defaults == set(NAMES.values()) and set(targets) == {(t, op) for t in defaults for op in DEFAULTS}
            and len({token for token, _ in targets.values()}) == 20, "missing or ambiguous implementation")
    return dll, answers, targets


def routes(name, value):
    if name == "Scope":
        return [(RIGHT, "UInt64", False), (RIGHT, "UInt32", False)]
    if name == "Owners":
        return [(OWNER, "Int64", False), (OWNER, "UIntPtr", False)]
    if name == "Inverted":
        return [(RANGE, "Int32", True)]
    if name == "NarrowFault":
        return [(RANGE, "SByte", True), (RANGE, "UInt16", False)]
    if name == "WideFault":
        return [(RANGE, "UIntPtr", True)]
    if name == "Combined":
        types = NAMES.values()
    elif name == "Callback":
        types = ("Int64", "UIntPtr")
    elif name == "Caught":
        types = ("IntPtr" if value < 0 else "UInt32",)
    else:
        types = (NAMES[name],)
    return [(RANGE, receiver, False) for receiver in types]


def failure(entry):
    label = "System.Math::ThrowMinMaxException"
    helper = (entry, CORE, CLAMP, "IL_0011", "2B000832", CORE, THROW, label)
    getter = (entry, CORE, THROW, "IL_0000", "060020DB", CORE, "060020DB", "System.SR::get_Argument_MinMaxValue")
    yield line(*helper, "enter")
    yield line(*getter, "enter")
    yield line(entry, CORE, "060020DB", "IL_0005", "06001F56", CORE, "06001F56", "System.SR::GetResourceString",
               "service")
    yield line(*getter, "return")
    yield line(entry, CORE, THROW, "IL_0011", "06001F58", CORE, "06001F58", "System.SR::Format", "service")
    yield line(entry, CORE, THROW, "IL_0016", "06000C87", CORE, "06000C87", "System.ArgumentException::.ctor", "service")
    yield line(entry, CORE, THROW, "IL_001B", "00000000", CORE, THROW, label, "throw")
    yield line(*helper, "unwind")


def verify_events(out, answers, targets):
    trace = (out / "after.dispatch.tsv").read_bytes().splitlines(keepends=True)
    control = (out / "before.managed.tsv").read_bytes().splitlines(keepends=True)
    counts = Counter()
    expected, start = [], 0

    def predicate(entry, parent, receiver, op):
        child = (entry, CORE, parent, "IL_0002", COMPARISONS[op][1], CORE, *targets[receiver, op])
        expected.extend((line(*child, "enter"), line(*child, "return")))
        counts[receiver, op] += 1

    for name in answers:
        entry = "Entry::" + name
        if name in CONTROLS:
            expected.extend(row for row in control if row.startswith(entry.encode() + b"\t"))
            continue
        for value in INPUTS:
            for site, receiver, failed in routes(name, value):
                where = trace.index(site.call(entry), start)
                require(trace[where + 1] == line(LABEL, site.at, "20001" if failed else "20000",
                                                  CLAMP, entry, site.token), "wrong root binding")
                start = where + 2
                frame = (entry, APP, site.token, site.at, site.member, CORE, CLAMP, LABEL)
                expected.append(line(*frame, "enter"))
                predicate(entry, CLAMP, receiver, "MaxNative")
                if failed:
                    expected.extend(failure(entry))
                else:
                    for op, at, ref in NESTED:
                        nested = (entry, CORE, CLAMP, at, ref, CORE, DEFAULTS[op], NUMBER + "::" + op)
                        expected.append(line(*nested, "enter"))
                        predicate(entry, DEFAULTS[op], receiver, op)
                        expected.append(line(*nested, "return"))
                expected.append(line(*frame, "unwind" if failed else "return"))
    require(len(trace) == 664 and len(expected) == 1920 and set(counts) == set(targets) and
            sum(counts.values()) == 435, "wrong totals")
    require((out / "after.managed.tsv").read_bytes() == b"".join(expected), "wrong physical frame or event")
    require(sum(b"\t10119\t" in row for row in trace) == 10 and
            digest(out / "after.dispatch.tsv") == "3d6d02861079faed10c07e533e105a4dd50e782926c163121081e9e4839e948e",
            "unrecorded adapter or changed dispatch")
    with (out / "observed.tsv").open("x", encoding="utf8", newline="") as stream:
        stream.write("receiver\tcomparison\tslot\tconcrete\tcalls\n")
        for (owner, op), count in sorted(counts.items()):
            stream.write(f"{owner}\t{COMPARISONS[op][3]}\t{COMPARISONS[op][2]}\t{targets[owner, op][0]}\t{count}\n")
    print("PASS 155 ClampNative entries, 280 nested defaults, 435 comparisons, 15 throws, 45 services")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers, targets = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        result, _, _ = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            refused = label == "before" and name not in (*CONTROLS, "Signed32", "Inverted")
            for value, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                wanted = (sentinel, 5) if refused else (expected, 0)
                require(result[name, value] == wanted, f"{label} {name} input={value}")
        print("PASS", label, len(result), "rows", Counter(row[1] for row in result.values()))
    require(digest(out / "before.managed.tsv") == "18b2342a696b95113c79be549c08d2b44f2ca40b3a798ecd75bab56e58d2c82c"
            and digest(out / "before.dispatch.tsv") == "665f09f1035231dcf3b3de6a126d38e861d6dbb3344f055493adb4992ef9072d",
            "wrong predecessor")
    verify_events(out, answers, targets)
    if args.probe:
        result = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=300)
        (out / "probe.log").write_bytes(result.stdout + result.stderr)
        require(not result.returncode and b"System.ArgumentException" in result.stdout and
                b"origin=0x06000693 IL_001B [System.Private.CoreLib.dll!System.Math.ThrowMinMaxException]"
                in result.stdout, "integer clamp probe or exception origin failed")
        print(result.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field not in ("probe", "replay"), type=Path)
    check(parser.parse_args())
