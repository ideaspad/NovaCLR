"""Audit constrained Priority returns with module-scoped operands, not slot names."""
from collections import Counter
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import subprocess

from constrained_order_priority import CLIENT, CORE, digest, edges, line
from decimal_cases import PROJECT
from external_cases import build
from migration import require


BINDINGS = "509e135427349c1104b0c3fe7d72e3ff54f338adbe80b962bb01820e0b091cc6"
IMAGES = "8cca4863c1407d5970cae7ccbe5c216aad943192388d6d24a8cd6b1c128ad7af"
CORE_IMAGE = CORE.encode()
OWNER = "NumericWide32Cases::"
INTERFACE = "System.Numerics.INumber" + chr(96) + "1"
SCALE = "NamedMath32Cases::Scale"
FLOAT_ENTRY = "NamedMath32Cases::GenericScale"
FLOAT_CALL = line(SCALE, "IL_0036", "28", "0A00349F", FLOAT_ENTRY, "06001235")
CONTROLS = {line(SCALE, "IL_0030", "10119", tag, FLOAT_ENTRY, "06001235"): 5
            for tag in ("0C00004A", "0D00004A")}


@dataclass(frozen=True)
class Binding:
    entry: str
    public: str
    invoke: str
    spec: str
    caller: str
    method: str
    constraint: str
    site: str
    member: str
    name: str
    slot: str
    concrete: str
    offset: str
    helper: str

    def outer(self):
        entry = OWNER + self.entry
        return line(entry, self.invoke, "28", self.spec, entry, self.public)

    def call(self):
        return line(OWNER + self.caller, self.site, "28", self.member, OWNER + self.entry, self.method)

    def returned(self):
        return line("System.Int32::" + self.name, self.site, "20000", self.concrete,
                    OWNER + self.entry, self.method)

    def rows(self):
        entry = OWNER + self.entry
        return [line(entry, CORE, self.concrete, self.offset, self.helper, CORE, self.helper,
                     "System.Math::" + self.name),
                line(entry, CLIENT, self.method, self.site, self.member, CORE, self.concrete,
                     "System.Int32::" + self.name)]


def reference(client, temp):
    require(digest(client) == CLIENT, "wrong Priority image")
    code = Path(__file__).with_name("PriorityOrderSites.cs.in").read_text(encoding="utf8")
    app = build(temp / "cli", "OrderMap", code, "<OutputType>Exe</OutputType>" + PROJECT)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", app, client],
                            capture_output=True, check=True, timeout=120)
    (temp / "sites.tsv").write_bytes(result.stdout)
    (temp / "images.tsv").write_bytes(result.stderr)
    return bindings(temp)


def bindings(folder):
    require(digest(folder / "sites.tsv") == BINDINGS and digest(folder / "images.tsv") == IMAGES,
            "wrong generic map or framework")
    actual = [Binding(*s.split("\t")) for s in (folder / "sites.tsv").read_text().splitlines()]
    result = {item.name: item for item in actual}
    require(len(actual) == 3 and set(result) == {"Max", "Min", "Sign"}, "ambiguous interface slots")
    by_call = {call: (new, child, parent) for _, (call, new, child, parent, _) in edges()}
    for item in actual:
        require(by_call.get(item.call()) == (item.returned(), *item.rows()), "wrong CLI path")
    return result


def dispatch(before, after, mapping):
    """Keep the original call in both streams. Change only its completed route."""
    selected = dict(edges())
    wrappers = {record.outer() for record in mapping.values()}
    calls = {record.call() for record in mapping.values()}
    seen = Counter()
    controls = Counter()
    sequence = []
    previous = None
    insertions = []
    for number, (old, new) in enumerate(zip_longest(before, after), 1):
        require(old and new, f"dispatch length changed at {number}")
        if old in selected:
            call, replacement, child, parent, _ = selected[old]
            require(previous == call and new == replacement, f"wrong order edge at {number}")
            seen[old] += 1
            insertions.extend((child, parent))
        else:
            require(old == new, f"unrelated dispatch changed at {number}")
            if old in wrappers or old in calls:
                seen[old] += 1
                sequence.append(old)
            if old in CONTROLS:
                require(previous == FLOAT_CALL, f"wrong floating control at {number}")
                controls[old] += 1
            elif b"\t10119\t" in old:
                tag = old.split(b"\t", 4)[3]
                require(tag[-2:] not in (b"47", b"4A", b"4D"), "unexpected order adapter")
        previous = old
    expected = {outer: 5 for outer in wrappers}
    for service, (call, _, _, _, count) in selected.items():
        expected[service] = expected[call] = count
    require(seen == expected and controls == CONTROLS, "wrong caller, call or control totals")
    # Preserve the actual path per input. The fourth Positive case skips
    # Sign, while all Range invocations visit Min then Max exactly once.
    sign = mapping["Sign"]
    low = mapping["Min"]
    high = mapping["Max"]
    route = []
    for case in range(5):
        route.append(sign.outer())
        if case != 3:
            route.append(sign.call())
    route.extend([low.outer(), low.call(), high.call()] * 5)
    require(sequence == route, "incorrect closed invocation or skipped branch")
    return insertions


def targets(mapping):
    expected = {}
    for edge in mapping.values():
        expected[edge.slot] = INTERFACE + "::" + edge.name
        expected[edge.concrete] = "System.Int32::" + edge.name
        expected[edge.helper] = "System.Math::" + edge.name
    require(len(expected) == 9, "duplicate MethodDef")
    return {k.encode(): v.encode() for k, v in expected.items()}


def visit(row, expected, counts):
    # Legacy records describe successful returns. Typed graphs are counted
    # at entry only. A service, return, throw or unwind is not another body.
    fields = row.rstrip(b"\r\n").split(b"\t")
    require(len(fields) in (8, 9), "bad managed event shape")
    if fields[5] != CORE_IMAGE or fields[6] not in expected:
        return
    require(fields[7] == expected[fields[6]], "wrong CoreLib method")
    if len(fields) == 8 or fields[8] == b"enter":
        counts[fields[6].decode()] += 1


def managed(before, after, mapping, insertions):
    expected = targets(mapping)
    prefixes = tuple({(OWNER + edge.entry + "\t").encode() for edge in mapping.values()})
    old = Counter()
    added = Counter()
    pos = 0
    kept = 0
    for number, row in enumerate(after, 1):
        if row.startswith(prefixes):
            require(pos < len(insertions) and insertions[pos] == row, f"wrong physical return at {number}")
            visit(row, expected, added)
            pos += 1
        else:
            require(pos % 2 == 0, f"split child and parent at {number}")
            require(next(before, None) == row, f"unrelated managed change at {number}")
            visit(row, expected, old)
            kept += 1
    require(pos == 28 and pos == len(insertions) and next(before, None) is None, "incomplete linked stream")
    for edge in mapping.values():
        require(not old[edge.slot] and not added[edge.slot], "unexpected default body execution")
        for target in (edge.concrete, edge.helper):
            require(old[target] and added[target] == (4 if edge.name == "Sign" else 5),
                    f"wrong physical method count {target}")
    return old, added, kept
