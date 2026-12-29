"""Replay the two Half.Create MethodSpecs migrated in Priority batch 48.

Use --input PRIOR --index Y47/declarations.csv --before Y47-capture
--after Y48-capture --out FRESH. --verify ARCHIVE checks the tables alone.
"""
from collections import Counter, defaultdict

from priority_decimal_create import BEFORE as PREVIOUS, TYPE, EQUAL, VISITS
from priority_decimal_integer import DecimalSite
from priority_replay import (
    CORE_SHA, FIELDS, INVENTORY, SITE_HASH, Migration, digest, priority, require, rows, run, signed,
)

AUDIT = "3a77408639e6de5ae0f15485a47f96512eee73a9f3ee6dd1d28160485e124d69"
MANAGED = "5d832792b3d08c224410284081e87835210d714f7ef261fa47cbff4f26d683e7"
INDEX = "bc45df9fe34d4252a4763f93fdaeb279501ac651eef6350c488c29f6b7c537ad"
OUTPUTS = {
    "by-task.csv": "0247acae2b42791e9f0094c42e806d1f3d8f11ecca2248e4e223960292324dbd",
    "changes.csv": "ef33609ef143d83e41cfb87bbc374c17048d8cad087d6b9138e56bde64e76afb",
    "declarations.csv": "4b61ba125058faa970a8ae457b987981264fd800cc2120a427ea69840fa39b1e",
}

CHECKED, SATURATING, TRUNCATING = "06001521", "06001522", "06001523"
HELPER, INTEGER, SINGLE = "06001535", "060014A4", "060014A7"
TO_BITS, FROM_BITS, TO_HALF = "06000D51", "06000D52", "06000D54"
CAST, CTOR, NAN = "06008369", "06001472", "06001D95"
ABS = ("06001E1C", "060006B6", "06000638")
MIN = ("06001E15", "060006BF", "06000679")
MAX = ("06001E12", "060006BD", "0600066B")
HALF = "valuetype [System.Runtime]System.Half"


def create(token, operation, handler):
    return dict(signed.DECLARATION, type="System.Half", tokens=token, name="Create" + operation,
                signature="cc=10 arity=1 required=1 (!!0)->" + HALF, handler_ids="MathScalar/" + handler)


def operator(token, source, handler):
    return dict(signed.DECLARATION, type="System.Half", tokens=token, name="op_Explicit",
                signature=f"cc=00 arity=0 required=1 ({source})->{HALF}", handler_ids=handler)


BEFORE = {
    CHECKED: create(CHECKED, "Checked", "81087D85"),
    SATURATING: create(SATURATING, "Saturating", "810D7E85"),
    TRUNCATING: create(TRUNCATING, "Truncating", "810C7F85"),
    INTEGER: operator(INTEGER, "Int32", "MathScalar/00007181"),
    SINGLE: operator(SINGLE, "Single", "Decimal/00010C0F"),
    TO_HALF: dict(signed.DECLARATION, task="TASK-047", type="System.BitConverter", tokens=TO_HALF,
                  name="UInt16BitsToHalf", signature="cc=00 arity=0 required=1 (UInt16)->" + HALF,
                  handler_ids="BitConverter/0000003E"),
    TYPE: PREVIOUS[TYPE],
    EQUAL: PREVIOUS[EQUAL],
}
TARGETS = {
    **{key: row["type"] + "::" + row["name"] for key, row in BEFORE.items()},
    HELPER: "System.Half::TryConvertFrom",
    TO_BITS: "System.BitConverter::SingleToUInt32Bits",
    FROM_BITS: "System.BitConverter::UInt32BitsToSingle",
    CTOR: "System.Half::.ctor",
    CAST: "System.Runtime.CompilerServices.Unsafe::BitCast",
    NAN: "System.Single::IsNaN",
    **{token: "System." + owner + "::" + name
       for name, methods in (("Abs", ABS), ("Min", MIN), ("Max", MAX))
       for owner, token in zip(("Single", "MathF", "Math"), methods)},
}
# Priority MethodSpec or MemberRef operand, declaration, closed parameter,
# prior native handler family and total visits. Each operator still has
# native direct callers, even though new child calls execute its IL.
SITES = {
    "2B000347": (CHECKED, "Int32", "100E5", 5),
    "2B000348": (SATURATING, "Double", "100E5", 5),
    "2B000349": (TRUNCATING, "Single", "100E5", 5),
    "0A002E86": (INTEGER, "", "100E5", 40),
    "0A0016AA": (SINGLE, "", "100C7", 215),
    "0A000734": (TO_HALF, "", "100A3", 30),
    "0A00003F": (TYPE, "", "10052", 7385),
    "0A00004D": (EQUAL, "", "100B1", 2977),
}
MIGRATED = {"2B000347", "2B000349"}
# Five inputs except for conditional sites. The Type sites already have
# exact counts in the earlier Decimal.Create batch.
EXCEPTIONS = {
    1: "060010AE/001B 060010FA/0014 060010FA/0020 060010FA/002C 060010FA/0038",
    3: "0600108C/000C 06001091/000C 06001092/000C 06001093/000C "
       "06001395/0012 06001396/0012 0600139B/000A 0600139D/0013",
    4: "06001091/0028 06001092/0028 060010F1/0004 060010F2/0004",
}
COUNTS = {**VISITS, **{pos: n for n, line in EXCEPTIONS.items() for pos in line.split()}}


def inventory():
    require(digest(INVENTORY) == SITE_HASH, "wrong Priority site inventory")
    bindings = {}
    for raw, (token, source, _, _) in SITES.items():
        d = BEFORE[token]
        args = f"method<{source}>" if source else ""
        key = priority.binding(d["assembly_identity"], d["type"], d["name"], d["signature"], args)
        require(key not in bindings, "duplicate Half binding")
        bindings[key] = raw
    for row in rows(INVENTORY):
        if row["binding"] in bindings:
            raw = bindings[row["binding"]]
            require((row["token"], row["opcode"]) == (raw, "28"), "wrong Half operand")
            yield DecimalSite(raw, row["entry"], row["method"], row["site"], raw, row["caller"], "28")


def children(site, visit):
    """Expected CoreLib call order for the five fixed finite Priority inputs."""
    require(site.raw in MIGRATED and 0 <= visit < 5, "unexpected Half visit")
    root = SITES[site.raw][0]

    def edge(parent, offset, child, body=(), raw=None):
        frame = (site.entry, CORE_SHA, parent, f"IL_{offset:04X}", raw or child, CORE_SHA, child, TARGETS[child])
        if child == CAST:
            yield (*frame, "service")
        else:
            yield (*frame, "enter")
            yield from body
            yield (*frame, "return")

    def tests(parent, offsets):
        for off in offsets:
            yield from edge(parent, off, TYPE)
            yield from edge(parent, off + 10, TYPE)
            yield from edge(parent, off + 15, EQUAL)

    def bits(parent, offset, child):
        spec = "2B00023B" if child == TO_BITS else "2B00023C"
        yield from edge(parent, offset, child, edge(child, 1, CAST, raw=spec))

    def absolute():
        yield from bits(ABS[2], 1, TO_BITS)
        yield from bits(ABS[2], 12, FROM_BITS)

    def scalar(offset, chain):
        first, second, third = chain
        inner = absolute() if chain == ABS else edge(third, 5, NAN)
        position = 1 if chain == ABS else 2
        yield from edge(SINGLE, offset, first, edge(first, position, second, edge(second, position, third, inner)))

    def floating():
        yield from bits(SINGLE, 1, TO_BITS)
        yield from edge(SINGLE, 0x11, NAN)
        yield from scalar(0x1E, ABS)
        yield from scalar(0x2B, MIN)
        yield from bits(SINGLE, 0x38, FROM_BITS)
        yield from scalar(0x3D, MAX)
        yield from bits(SINGLE, 0x42, TO_BITS)
        yield from bits(SINGLE, 0x5A, FROM_BITS)
        yield from bits(SINGLE, 0x63, TO_BITS)
        yield from edge(SINGLE, 0x8E, TO_HALF, edge(TO_HALF, 1, CTOR))

    def helper():
        offsets = (5, 0x3A, 0x6F, 0xA4, 0xD9, 0x110, 0x147, 0x17E)
        if root == CHECKED:
            yield from tests(HELPER, offsets[:3])
            yield from edge(HELPER, 0x93, INTEGER, edge(INTEGER, 2, SINGLE, floating()))
        else:
            yield from tests(HELPER, offsets)
            yield from edge(HELPER, 0x1A4, SINGLE, floating())

    yield from tests(root, (5,))
    yield from edge(root, 0x2C, HELPER, helper(), "2B0002DD")


class HalfMigration(Migration):
    def __init__(self):
        self.declarations = {raw: BEFORE[token] for raw, (token, *_) in SITES.items()}
        self.controls = SITES.keys() - MIGRATED
        self.children = children
        self.sites = tuple(inventory())
        self.calls = {s.dispatch(s.opcode, s.raw): s for s in self.sites}
        self.expected = {s: COUNTS.get(s.caller + "/" + s.offset[3:], 5) for s in self.sites}
        require(len(self.calls) == len(self.sites) == 1260, "wrong or duplicate Half sites")
        require(set(COUNTS) <= {s.caller + "/" + s.offset[3:] for s in self.sites}, "missing signed control")
        totals = Counter()
        for s, n in self.expected.items():
            totals[s.raw] += n
        require(totals == {raw: spec[3] for raw, spec in SITES.items()}, "wrong Half visits")

    def routes(self, site):
        token, _, family, _ = SITES[site.raw]
        handler = BEFORE[token]["handler_ids"].split("/")[1]
        old = site.dispatch(family, handler)
        new = old if site.raw in self.controls else site.dispatch("20000", token, TARGETS[token])
        return old, new

    def changes(self, counts):
        edges = self.edges(counts)
        nested = Counter()
        for (_, _, child), hits in edges.items():
            nested[child] += hits
        require(nested == {TYPE: 130, EQUAL: 65, HELPER: 10, INTEGER: 5, SINGLE: 10, CTOR: 10,
                           TO_BITS: 40, FROM_BITS: 30, TO_HALF: 10, NAN: 30,
                           **dict.fromkeys(ABS + MIN + MAX, 10)}, "wrong Half child counts")
        result = []
        for raw, (token, _, family, _) in SITES.items():
            if raw not in MIGRATED and token not in (INTEGER, SINGLE, TO_HALF):
                continue
            row = BEFORE[token]
            roots = [s for s in self.sites if s.raw == raw and raw in MIGRATED]
            controls = sum(counts[s] for s in self.sites if s.raw == raw and raw in self.controls)
            sites = " ".join(f"{s.caller}/{s.offset}/{raw}/{counts[s]}" for s in roots)
            handler = row["handler_ids"]
            direct = f"{raw}/{family}/{handler.split('/')[1]}/{controls}" if controls else ""
            parents = " ".join(f"{m}/{at}/{hits}" for (m, at, c), hits in sorted(edges.items()) if c == token)
            events = Counter(e.split(b"\t")[-1].strip() for s in roots for i in range(counts[s])
                             for e in self.events(s, i))
            result.append(dict(row, after="NATIVE+ORIGINAL" if controls else "ORIGINAL",
                               handler_ids=handler if controls else "", prior_handler=handler,
                               direct=str(sum(counts[s] for s in roots)), sites=sites, nested=str(nested[token]),
                               nested_sites=parents, native_controls=str(controls), control_sites=direct,
                               services=str(events[b"service"]), events=str(events.total())))
        require(len(result) == 5 and sum(int(r["events"]) for r in result) == 950 and
                sum(int(r["services"]) for r in result) == 70, "wrong Half changes")
        return sorted(result, key=lambda r: (r["type"], r["name"], r["signature"]))

    def classify(self, table, counts):
        delta = self.changes(counts)
        updates = {row["tokens"]: row for row in delta}
        remaining = set(BEFORE)
        tasks = defaultdict(Counter)
        for row in table:
            row["before"] = row["after"]
            token = row["tokens"]
            if row["module"] == "System.Private.CoreLib" and token in BEFORE:
                require(token in remaining and row == BEFORE[token], f"wrong prior declaration {token}")
                remaining.remove(token)
                if token in updates:
                    row.update(after=updates[token]["after"], handler_ids=updates[token]["handler_ids"])
            require(row["after"] in FIELDS, "unknown Half classification")
            tasks[row["task"]][row["after"]] += 1
        require(not remaining, f"missing Half declarations {remaining}")
        tasks["TOTAL"] = sum(tasks.values(), Counter())
        return delta, tasks


migration = HalfMigration()

if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
