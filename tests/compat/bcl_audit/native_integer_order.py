"""Validate integer default bodies on both Priority hosts with --baseline, --hosts, --runtime and --out.

Pass --replay DIR for the pinned reference assembly or omit it to rebuild with SDK 10.0.403.
Pass --probe EXE for the native cross-binding checks. The official Priority inputs are unchanged.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, INPUTS, digest, invoke
from external_cases import build
from migration import require
from native_order_records import COMPARISONS, NativeSite
from number_order_records import DEFAULTS, line
from scalar_cases import framework

APP = "6697a13ff73d0291708f890e418612254b6e662cdfa14e7082914275748f38be"
SITES = "99971d338a8b33d80eac34b3f7682edb6b383d57532f3c6a0f23ac938f2c70c6"
ORACLE = "e45094b117b21a8019b38cebfb2c6aadc41d9d027b6000f5c34bd5115df85d6e"
NAMES = {
    "Signed8": "SByte", "Unsigned8": "Byte", "Signed16": "Int16", "Unsigned16": "UInt16",
    "Signed32": "Int32", "Unsigned32": "UInt32", "Signed64": "Int64", "Unsigned64": "UInt64",
    "SignedPointer": "IntPtr", "UnsignedPointer": "UIntPtr",
}
RANGE = (NativeSite("Entry::Range", "06000001", "IL_0002", "0A00000D", "MaxNative"),
         NativeSite("Entry::Range", "06000001", "IL_000E", "0A00000E", "MinNative"))
RIGHT = NativeSite("Entry::Right", "06000002", "IL_0002", "0A00000F", "MaxNative")
OWNER = NativeSite("Bound`1::Low", "06000019", "IL_0002", "0A000047", "MinNative")


def fixture(folder, replay):
    dll = folder / "client/bin/Release/net10.0/NativeIntegerOrder.dll"
    if not replay:
        source = Path(__file__).with_name("NativeIntegerOrder.cs.in").read_text(encoding="utf8")
        actual = build(folder / "client", "NativeIntegerOrder", source, "<OutputType>Exe</OutputType>" + PROJECT)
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
        receiver, op, slot, ref, abstract, predicate, child, name, code = row.split("\t")
        require(slot == DEFAULTS[op] and (ref, abstract, predicate) == COMPARISONS[op][1:4] and
                receiver.startswith("System.") and name.endswith("." + predicate) and code.startswith("0203FE"),
                "wrong comparison shape")
        targets[receiver[7:], op] = child, receiver + "::" + name
    require(set(targets) == {(t, op) for t in NAMES.values() for op in DEFAULTS} and
            len({token for token, _ in targets.values()}) == 20, "missing private implementation")
    return dll, answers, targets


def routes(name, value):
    if name == "Scope":
        return [(RIGHT, "UInt64"), (RIGHT, "UInt32")]
    if name == "Owners":
        return [(OWNER, "Int64"), (OWNER, "UIntPtr")]
    if name == "FloatControl":
        return []
    if name == "Combined":
        types = NAMES.values()
    elif name == "Callback":
        types = ("Int64", "UIntPtr")
    elif name == "Caught":
        types = ("IntPtr" if value < 0 else "UInt32",)
    else:
        types = (NAMES[name],)
    return [(site, receiver) for receiver in types for site in RANGE]


def verify_events(out, answers, targets):
    trace = (out / "after.dispatch.tsv").read_bytes().splitlines(keepends=True)
    child_counts = Counter()
    expected, start = [], 0
    for name in answers:
        entry = "Entry::" + name
        for value in INPUTS:
            for site, receiver in routes(name, value):
                where = trace.index(site.call(entry), start)
                require(trace[where + 1] == site.result(entry), "wrong root binding")
                start = where + 2
                op = site.operation
                token, label = targets[receiver, op]
                parent = site.events(entry, APP)
                child = (entry, CORE, DEFAULTS[op], "IL_0002", COMPARISONS[op][1], CORE, token, label)
                expected.extend((parent[0], line(*child, "enter"), line(*child, "return"), parent[-1]))
                child_counts[receiver, op] += 1
    require(len(trace) == 814 and len(expected) == 1000 and set(child_counts) == set(targets), "wrong totals")
    require((out / "after.managed.tsv").read_bytes() == b"".join(expected), "wrong physical frame or event")
    require((out / "before.dispatch.tsv").read_bytes() ==
            b"".join(row for row in trace if row.split(b"\t")[4] in (b"Entry::Signed32", b"Entry::FloatControl")),
            "changed old controls")
    require(sum(b"\t10119\t" in row for row in trace) == 20 and
            digest(out / "after.dispatch.tsv") == "b5d98a34f0a64c2a7799e1ef4f6714150d161103a4ac2cda0f6ffbb1f7f6cf39",
            "unrecorded adapter or changed dispatch")
    with (out / "observed.tsv").open("x", encoding="utf8", newline="") as stream:
        stream.write("receiver\tdefault\tmethod\tcomparison\tconcrete\tcalls\n")
        for (owner, op), count in sorted(child_counts.items()):
            stream.write(f"{owner}\t{op}\t{DEFAULTS[op]}\t{COMPARISONS[op][2]}\t{targets[owner, op][0]}\t{count}\n")
    print("PASS 250 default entries and 250 executed comparisons, 20 private implementations, 20 floating controls")


def check(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    deps = framework(args.runtime.resolve())
    require(digest(deps[1]) == CORE, "wrong implementation")
    dll, answers, targets = fixture(args.replay.resolve() if args.replay else out, bool(args.replay))
    for hosts, label in ((args.baseline, "before"), (args.hosts, "after")):
        result, _, _ = invoke(hosts.resolve(), out, label, deps, dll, answers)
        for name, values in answers.items():
            refused = label == "before" and name not in ("Signed32", "FloatControl")
            for value, expected in zip(INPUTS, values):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                wanted = (sentinel, 5) if refused else (expected, 0)
                require(result[name, value] == wanted, f"{label} {name} input={value}")
        print("PASS", label, len(result), "rows", Counter(row[1] for row in result.values()))
    require(digest(out / "before.managed.tsv") == "313e0594f46272f0ad5c21e4d5a0857fdb43976650a626cb7495f8db5f94d29e",
            "wrong predecessor")
    verify_events(out, answers, targets)
    if args.probe:
        result = subprocess.run([args.probe.resolve(), dll, *deps], capture_output=True, timeout=300)
        (out / "probe.log").write_bytes(result.stdout + result.stderr)
        require(not result.returncode, "native order probe failed")
        print(result.stdout.decode().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "hosts", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + field, required=field not in ("probe", "replay"), type=Path)
    check(parser.parse_args())
