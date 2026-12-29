"""Verify five string AsSpan overloads, nested range IL and borrowed UTF-16 slices."""
import argparse
from collections import Counter
import csv
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest
from external_cases import build
from migration import require, run
from scalar_cases import args, framework

MEMORY = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
ROOT = "System.MemoryExtensions::AsSpan"
# Counts from the branches exercised by the five host inputs (entries, unwinds).
OVERLOADS = {
    "0600194D": (15, 0), "0600194E": (20, 7), "0600194F": (35, 10),
    "06001950": (70, 20), "06001951": (45, 12),
}
DRIVER = r"""
public static class Oracle
{
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var m in typeof(StringSpans).GetMethods(System.Reflection.BindingFlags.Public |
                                                        System.Reflection.BindingFlags.Static))
        {
            var f = m.CreateDelegate<Converter<int,int>>();
            Console.WriteLine($"StringSpans\t{m.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }
    }
}
"""


def read(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.reader(stream, delimiter="\t"))


def invoke(hosts, images, caller, out, label, selected, rejected=False):
    cases = out / (label + ".tsv")
    cases.write_text("".join("\t".join(row) + "\n" for row in selected), encoding="ascii")
    dispatch = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    logs = []
    for name, traces in (("priority_plain", []), ("bcl_audit_host", [dispatch, managed])):
        output = run(hosts / (name + ".exe"), *args(images), caller, cases, *traces, status=int(rejected))
        (out / (label + "." + name + ".log")).write_bytes(output.encode("utf-8"))
        logs.append(output.splitlines())
    require(logs[0] == logs[1], label + " host disagreement")
    n = len(selected)
    counts = f"NovaCLR priority methods={n} rows={n * 5} exceptions=0"
    if rejected:
        require(not dispatch.read_bytes() and not managed.read_bytes(), label + " reached execution")
        errors = [f"{owner}::{name} input={x} expected={v} actual=-2147483648 status=5"
                  for owner, name, *values in selected for x, v in zip(INPUTS, values)]
        observed = [line for line in logs[0] if not line.startswith("  invoke: ")]
        require(observed == [counts, *errors], label + " wrong rejection")
    else:
        passed = [f"PASS {row[0]}::{row[1]} 5" for row in selected]
        require(logs[0] == [*passed, counts], label + " mismatched rows")
    return read(dispatch), read(managed)


def evidence(caller, dispatch, events):
    # Each direct managed edge must correspond to the exact client call,
    # including forwarded calls where the entry and actual caller differ.
    client = digest(caller)
    stack, roots, raw = [], [], []
    actions = Counter()
    for row in events:
        require(len(row) == 9, "bad event shape")
        entry, source, parent, il, operand, target, token, name, action = row
        if not stack and name != ROOT:
            continue
        require(target == CORE, "unexpected CoreLib identity")
        if action == "enter":
            if stack:
                require(source == CORE and parent == stack[-1][6], "wrong nested caller")
            else:
                require(source == client and token in OVERLOADS, "wrong client or overload")
            stack.append(row)
        elif action in ("return", "unwind"):
            require(stack and stack.pop()[:8] == row[:8], "unpaired return or unwind")
            if not stack:
                roots.append((entry, parent, il, operand, token, "20000" if action == "return" else "20001"))
        else:
            require(stack and action in ("service", "throw") and source == CORE and parent == stack[-1][6],
                    "unmatched service or throw")
        actions[token, action] += 1
    require(not stack, "unclosed AsSpan frame")
    for i, (name, il, op, token, entry, method) in enumerate(dispatch):
        if name != ROOT:
            continue
        owner, site, call, operand, case, parent = dispatch[i - 1]
        require(i > 0 and owner.startswith("StringSpans::") and call == "28" and operand.startswith("0A") and
                (site, case, parent) == (il, entry, method), "unpaired AsSpan dispatch")
        raw.append((entry, method, il, operand, token, op))
    require(raw == roots, "dispatch and managed calls differ")
    for token, (entries, faults) in OVERLOADS.items():
        require(actions[token, "enter"] == entries and actions[token, "unwind"] == faults, token)
    expected = {
        "060009BF": 109,  # String.GetRawStringData
        "060015B0": 145,  # Index.GetOffset
        "06001CBA": 60,   # Range.GetOffsetAndLength
        "06002A7F": 45,   # ValueTuple<int,int> constructor
        "06001CD8": 109,  # ReadOnlySpan<char> constructor
        "060024BD": 34,   # ThrowHelper.GetArgumentName
    }
    for token, count in expected.items():
        require(actions[token, "enter"] == count, token + " missing nested IL")
    for token, count in (("06002475", 29), ("06002473", 5), ("06001CBB", 15)):
        require(actions[token, "throw"] == actions[token, "unwind"] == count, token + " exception route")
    for token, count in (("06001CE9", 20), ("06001CEA", 10)):
        require(sum(row[1] == client and row[6] == token and row[8] == "enter" for row in events) == count,
                token + " lost original Slice")
    print("verified", len(roots), "AsSpan invocations and", sum(actions.values()), "subtree events")


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    facade, core = framework(runtime)
    memory = runtime / "System.Memory.dll"
    require(digest(memory) == MEMORY, "unexpected System.Memory image")
    caller = build(out / "client", "StringSpanClient", source.read_text(encoding="utf-8") + "\n" + DRIVER,
                   "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=60)
    (out / "oracle.tsv").write_bytes(oracle)
    rows = read(out / "oracle.tsv")
    require(len(rows) == 26 and len({row[1] for row in rows}) == 26 and
            all(row[0] == "StringSpans" and len(row) == 7 for row in rows), "incomplete oracle")
    calls, events = invoke(hosts, [memory, facade, core], caller, out, "full", rows)
    evidence(caller, calls, events)
    one_each = [row for row in rows if row[1] in ("All", "Tail", "FromEnd", "Middle", "Window")]
    require(len(one_each) == 5, "missing dependency probes")
    for label, deps in (("bare", []), ("no-memory", [facade, core])):
        _, old = invoke(hosts, deps, caller, out, label, one_each)
        require(not any(row[7] == ROOT for row in old), "unexpected standalone AsSpan IL")
    for label, deps in (("no-core", [memory, facade]), ("no-facade", [memory, core]),
                        ("only-memory", [memory])):
        invoke(hosts, deps, caller, out, label, one_each, rejected=True)
    reverse = invoke(hosts, [core, facade, memory], caller, out, "reverse", rows)
    require(reverse == (calls, events), "load order changed dispatch or IL")
    print("PASS StringSpans 26 methods, 130 rows per host and 5 dependency configurations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringSpans.cs.in"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
