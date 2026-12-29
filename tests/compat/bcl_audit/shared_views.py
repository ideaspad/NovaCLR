"""Check original string and character memory views across collection and mutation.

Run with --hosts DIR --runtime FX --out NEW. The .NET oracle sees only the
unmodified fixture. Negative cases use a private copy and both NovaCLR hosts.
"""

import argparse
from collections import Counter
from pathlib import Path

from builder_append import digest, require
from builder_append_slice import prepare_fixture
from decimal_cases import INPUTS
from migration import run
from scalar_cases import args, framework
from string_span_transfer import MEMORY, invoke


NAMES = ["Identity", "Endpoints", "RefText", "RefMemory", "RefChunk", "CopyAndAlias", "Snapshot", "Nested"]
SITES = NAMES + ["Window"]
# Caller MemberRef, resolved CoreLib MethodDef, calls across the five inputs.
METHODS = {
    "0A000007": ("06001951", 15), "0A000011": ("0600194F", 10),
    "0A000012": ("0600194D", 10), "0A000013": ("0600194E", 5), "0A000018": ("06001950", 15),
    # Identity, Endpoints, CopyAndAlias and Nested each call AsMemory(string).
    # Identity calls the bounded overload twice, RefMemory and Snapshot once.
    "0A000008": ("06001952", 20), "0A00000C": ("06001955", 20),
    "0A000022": ("06004845", 5),  # CopyAndAlias calls Replace(char, char).
    "0A000009": ("06001CCA", 25), "0A000019": ("06001CC9", 10), "0A00000A": ("06001CCB", 95),
    "0A00000E": ("06001CD9", 80), "0A000014": ("06001CEA", 5), "0A000021": ("06001CE9", 5),
    "0A00001C": ("0600480A", 15), "0A00001B": ("060047ED", 10), "0A00001D": ("060047E9", 15),
    "0A00001E": ("06004858", 25), "0A00001F": ("06004859", 15), "0A000020": ("060047E8", 10),
    "0A000023": ("060047E2", 5),
}


def evidence(caller, core, dispatch, events):
    client, implementation = digest(caller), digest(core)
    stack, roots, paired = [], [], []
    nested, collects = Counter(), Counter()
    for row in events:
        require(len(row) == 9, "bad managed event")
        case, source, parent, il, operand, target, token, method, action = row
        require(target == implementation, "wrong CoreLib for the observed view")
        if action == "return":
            require(stack and stack.pop() == row[:-1], "unpaired view return")
            continue
        require(action in ("enter", "service"), "unexpected view event")
        if stack:
            require(source == implementation and parent == stack[-1][6] and case == stack[-1][0],
                    "wrong nested view origin")
            nested[(parent, token, action)] += 1
        else:
            require(source == client and action == "enter" and operand in METHODS and METHODS[operand][0] == token,
                    "unresolved view entry")
            roots.append((case, parent, il, operand, token, method))
        if action == "enter":
            stack.append(row[:-1])
    require(not stack, "unterminated managed edge")

    for i, (name, il, op, token, case, parent) in enumerate(dispatch):
        if op not in ("28", "6F") or (token not in METHODS and token != "0A00000F"):
            continue
        require(name.startswith("Entry::") and name[7:] in SITES, "wrong source method")
        require(parent == f"06{SITES.index(name[7:]) + 1:06X}", "wrong source token")
        require(case == ("Entry::Nested" if name == "Entry::Window" else name), "wrong top-level method")
        require(i + 1 < len(dispatch), "missing view dispatch")
        method, site, status, resolved, owner, actual = dispatch[i + 1]
        require((site, owner, actual) == (il, case, parent), "misattributed view dispatch")
        if token == "0A00000F":
            require(op == "28" and status == "10079" and resolved == "00000000", "missing GC.Collect")
            collects[name[7:]] += 1
        else:
            require(status == "20000" and resolved == METHODS[token][0], "fallback at a linked view site")
            paired.append((case, parent, il, token, resolved, method))
    require(roots == paired, "managed entries do not match their caller sites")
    require(Counter(row[3] for row in roots) == {tok: n for tok, (_, n) in METHODS.items()},
            "view entry count mismatch")
    require(collects == {name: 10 if name == "RefChunk" else 5 for name in SITES}, "missing collection")
    for edge, expected in {
        ("06001950", "06001CBA", "enter"): 15,
        ("06001951", "060009BF", "enter"): 15,
        ("06001952", "060009E2", "enter"): 20,
        ("06001952", "06001CC2", "enter"): 20,
        ("06001955", "060009E2", "enter"): 20,
        ("06001955", "06001CC2", "enter"): 20,
        ("06004845", "060047E5", "enter"): 5,
        ("06004845", "06004846", "enter"): 5,
        ("06001CCB", "060009BF", "enter"): 60,
        ("06001CCB", "06007BA9", "service"): 25,
        ("06001CCB", "06001CD8", "enter"): 95,
        ("06001CD9", "06008364", "service"): 80,
        ("06004859", "06001CC1", "enter"): 15,
    }.items():
        require(nested[edge] == expected, f"wrong view dependency {edge}")
    print(f"checked {len(roots)} direct IL entries, {len(events)} events and {sum(collects.values())} collections")


def reject(hosts, images, caller, out, rows):
    # Replace the final ldind.u2 / ldarg.0 / add / ret in three methods
    # with ldarg.0 / stind.i2 / ldc.i4.0 / ret. The value stack is valid,
    # but the address held across Collect is read-only for each source.
    raw = caller.read_bytes()
    read = bytes.fromhex("280F00000A4902582A")
    require(raw.count(read) == 3, "unexpected ref readonly sites")
    raw = raw.replace(read, bytes.fromhex("280F00000A0253162A"))
    # Window must never return its local span as a memory owner.
    good = bytes.fromhex("491F422E02022A062A")
    require(raw.count(good) == 1, "unexpected Window return")
    bad = out / "invalid" / caller.name
    bad.parent.mkdir()
    bad.write_bytes(raw.replace(good, bytes.fromhex("491F422E02022A072A")))
    selected = rows[2:5] + rows[7:]
    cases = out / "reject.tsv"
    cases.write_text("".join("\t".join(row) + "\n" for row in selected), encoding="ascii")
    expected = ["NovaCLR priority methods=4 rows=20 exceptions=0"]
    for row, method, at in zip(selected, (3, 4, 5, 9), ("0041", "002F", "0073", "0027"), strict=True):
        reason = "operand type mismatch" if method == 9 else "readonly character address"
        for x, answer in zip(INPUTS, row[2:], strict=True):
            sentinel = 2147483647 if answer == "-2147483648" else -2147483648
            expected.append(f"Entry::{row[1]} input={x} expected={answer} actual={sentinel} status=3")
            expected.append(f"  invoke: 0x06{method:06X} IL_{at}: {reason} [{bad.name}!Entry.{SITES[method - 1]}]")
    traces = [out / "reject.dispatch.tsv", out / "reject.managed.tsv"]
    for name in ("priority_plain", "bcl_audit_host"):
        extra = traces if name == "bcl_audit_host" else []
        output = run(hosts / (name + ".exe"), *args(images), bad, cases, *extra, status=1)
        (out / f"reject.{name}.log").write_text(output, encoding="utf-8")
        require(output.splitlines() == expected, "wrong failure, location or sentinel for illegal view")
    require(all(not path.stat().st_size for path in traces), "invalid view reached execution")
    print("refused 15 read-only stores and 5 invalid cross-frame returns per host")


def main():
    parser = argparse.ArgumentParser()
    for field in ("hosts", "runtime", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("SharedViews.cs.in"))
    options = parser.parse_args()
    hosts, runtime, out = options.hosts.resolve(), options.runtime.resolve(), options.out.resolve()
    facade, core = framework(runtime)
    memory = runtime / "System.Memory.dll"
    require(digest(memory) == MEMORY, "wrong System.Memory")
    images = [memory, facade, core]
    caller, rows = prepare_fixture(out, core, options.source.resolve(), "SharedViews", NAMES, ("System.Memory",))
    direct = invoke(hosts, images, caller, out, "full", rows)
    evidence(caller, core, *direct)
    reverse = invoke(hosts, images[::-1], caller, out, "reverse", rows)
    require(reverse == direct, "image registration order changed shared views")
    reject(hosts, images, caller, out, rows)
    print("PASS SharedViews 8 methods, 40 rows per host in both registration orders")


if __name__ == "__main__":
    main()
