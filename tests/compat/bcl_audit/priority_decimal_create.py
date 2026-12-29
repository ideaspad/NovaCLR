"""Replay Priority batch 45 with signed Decimal.Create MethodSpecs and nested calls.

Use --input PRIOR --index Y44/declarations.csv --before Y44-capture
--after Y45-capture --out FRESH from the checkout root. Only --verify ARCHIVE
is independent of the two captures. It checks the tables alone.
"""
from collections import Counter, defaultdict

from priority_decimal_integer import CTOR, DECLARATIONS, IMPLICIT, DecimalSite
from priority_replay import (
    CORE_SHA, FIELDS, INVENTORY, SITE_HASH, Migration, digest, priority, require, rows, run, signed,
)


AUDIT = "60a25ac69e6654430c170537a1810844d5a8cfcda9a9045623e545ee35ed536d"
MANAGED = "fd8e911385e37903be29c1cc31f27c6064602fa8b9cf7d9459edfabdbd9edbcc"
INDEX = "4b4b44fa605ebb54eb5c4e0e7ecf1f31daad02d8c201fc991561a3d364bd8695"
OUTPUTS = {
    "by-task.csv": "1ad6d32a4e57d1fe9357bd8d753c5f0caa2eeb40fc518b04054ba261899920ee",
    "changes.csv": "68b321f5e55b62c4340c30d741829173769055130ab3eed5dbf40924dbc2bfca",
    "declarations.csv": "5357e69c9be2ead788e897c2b0c74d1c5f87e0a9278b366636c9820c29d98594",
}
CHECKED, SATURATING, TRUNCATING = "06000421", "06000422", "06000423"
FROM_CHECKED, FROM, TO_CHECKED = "0600043B", "0600043E", "060016CF"
TYPE, EQUAL = "06000A81", "06000B35"
SHORT, LONG = "060003D3", "060003D8"
U32, U64 = "06000389", "0600038B"
DECIMAL = "valuetype [System.Runtime]System.Decimal"
RUNTIME_TYPE = "class [System.Runtime]System.Type"


def create(token, name, handler):
    return dict(signed.DECLARATION, type="System.Decimal", tokens=token, name="Create" + name,
                signature="cc=10 arity=1 required=1 (!!0)->" + DECIMAL, handler_ids="Decimal/" + handler)


def constructor(token, kind, handler):
    return dict(DECLARATIONS[CTOR], tokens=token, signature=f"cc=20 arity=0 required=1 ({kind})->Void",
                handler_ids="Decimal/" + handler)


def implicit(token, kind):
    return dict(DECLARATIONS[IMPLICIT], tokens=token, signature=f"cc=00 arity=0 required=1 ({kind})->{DECIMAL}",
                handler_ids="", before="UNKNOWN", after="UNKNOWN")


BEFORE = {
    CHECKED: create(CHECKED, "Checked", "00000000"),
    SATURATING: create(SATURATING, "Saturating", "0000003E"),
    TRUNCATING: create(TRUNCATING, "Truncating", "0000003E"),
    TYPE: dict(signed.DECLARATION, task="TASK-036", before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL",
               type="System.Type", tokens=TYPE, name="GetTypeFromHandle",
               handler_ids="TypeGetTypeFromHandle/00000000",
               signature="cc=00 arity=0 required=1 (valuetype [System.Runtime]System.RuntimeTypeHandle)->"
                         + RUNTIME_TYPE),
    EQUAL: dict(signed.DECLARATION, task="TASK-036", before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL",
                type="System.Type", tokens=EQUAL, name="op_Equality",
                handler_ids="ComponentEvent/0000000E",
                signature=f"cc=00 arity=0 required=2 ({RUNTIME_TYPE},{RUNTIME_TYPE})->Boolean"),
    U32: constructor(U32, "UInt32", "00000001"),
    U64: constructor(U64, "UInt64", "00000003"),
    SHORT: implicit(SHORT, "UInt16"),
    LONG: implicit(LONG, "UInt64"),
    CTOR: dict(DECLARATIONS[CTOR], before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL"),
    IMPLICIT: dict(DECLARATIONS[IMPLICIT], before="ORIGINAL", after="ORIGINAL", handler_ids=""),
}
TARGETS = {
    **{key: row["type"] + "::" + row["name"] for key, row in BEFORE.items()},
    FROM_CHECKED: "System.Decimal::TryConvertFromChecked",
    FROM: "System.Decimal::TryConvertFrom",
    TO_CHECKED: "System.Int32::System.Numerics.INumberBase<System.Int32>.TryConvertToChecked",
}
# Raw Priority operand -> declaration, closed source, opcode, native family, native operation.
SITES = {
    "2B000131": (CHECKED, "Int32", "28", "100C7", "00000000"),
    "2B000132": (CHECKED, "UInt64", "28", "100C7", "00000003"),
    "2B000133": (CHECKED, "Single", "28", "100C7", "00000038"),
    "2B000136": (CHECKED, "Double", "28", "100C7", "00000038"),
    "2B000134": (SATURATING, "Double", "28", "100C7", "0000003E"),
    "2B000135": (TRUNCATING, "Single", "28", "100C7", "0000003E"),
    "2B00013E": (TRUNCATING, "UInt16", "28", "100C7", "00000001"),
    "0A0015B2": (U32, "", "73", "100C7", "00000001"),
    "0A0015B3": (U64, "", "73", "100C7", "00000003"),
    "0A00003F": (TYPE, "", "28", "10052", "00000000"),
    "0A00004D": (EQUAL, "", "28", "100B1", "0000000E"),
}
MIGRATED = {"2B000131", "2B000132", "2B00013E"}
# Physical Type controls with other than five visits in the fixed prior trace.
# Keys are Priority caller MethodDef / byte offset, including delegate bodies.
CONTROL_VISITS = {
    1: """
        06000771/0056 06000771/0061 06000771/007E 06000771/008D 06000B7E/0016 06001558/0014
        06001559/0014 0600155A/0014 06001562/0024 06001563/0024 06001564/0024 06001565/0024
        06001569/0024 0600156A/0024 0600156B/0024 0600156C/0024 0600156E/0024 06001573/0018
        06001574/0018 060015C2/0018
    """,
    2: """
        06000826/0014 060008DC/0009 06000B80/004E 06000EE8/0015 06001555/0015 06001556/0015
        06001562/000C 06001562/0018 06001563/000C 06001563/0018 06001564/000C 06001564/0018
        06001565/000C 06001565/0018 06001568/0015 06001569/000C 06001569/0018 0600156A/000C
        0600156A/0018 0600156B/000C 0600156B/0018 0600156C/000C 0600156C/0018 0600156E/000C
        0600156E/0018 0600156F/0015 06001573/000C 06001573/0024 06001574/000C 06001574/0024
        06001599/004D 06001599/005C 060015A6/001B 060015AC/0015 060015AD/0015 060015BC/0021
        060015C2/000C 060015C2/0024 060015C3/0015 060015CD/0015 060015CF/0026 060015D0/0015
        060015DB/001F 060015DD/0015 06001B77/0015 06001B7A/0015 06001B7C/0015 06001B7D/0015
        06001B7E/0015 06001B7E/0030 06001B7F/0015 06001B80/0015 06001B81/0015
    """,
    3: """
        06000813/006A 06000826/0036 060008DC/002B 06000B7F/0018 06000B80/0018 06000B80/002F
        06000EE8/0009 06001555/0009 06001556/0009 06001568/0009 0600156F/0009 060015A6/000F
        060015AC/0009 060015AD/0009 060015C3/0009 060015CD/0009 060015D0/0009 060015DB/0013
        060015DD/0009 06001B77/0009 06001B7A/0009 06001B7C/0009 06001B7D/0009 06001B7E/0009
        06001B7E/0024 06001B7F/0009 06001B80/0009 06001B81/0009
    """,
    4: """
        06001558/0008 06001559/0008 0600155A/0008
    """,
    15: """
        06001F31/0023 06001F31/0028
    """,
    2345: """
        060015F2/003B 060015F2/0040
    """,
}
VISITS = {pair: n for n, pairs in CONTROL_VISITS.items() for pair in pairs.split()}


def inventory():
    require(digest(INVENTORY) == SITE_HASH, "wrong Priority site inventory")
    identities = {}
    for raw, (token, source, op, _, _) in SITES.items():
        d = BEFORE[token]
        args = f"method<{source}>" if source else ""
        key = priority.binding(d["assembly_identity"], d["type"], d["name"], d["signature"], args)
        identities[key] = raw, op
    for row in rows(INVENTORY):
        if row["binding"] in identities:
            raw, op = identities[row["binding"]]
            require((row["token"], row["opcode"]) == (raw, op), "wrong operand for Decimal.Create")
            yield DecimalSite(raw, row["entry"], row["method"], row["site"], raw, row["caller"], op)


def children(site, visit):
    root = SITES[site.raw][0]

    def edge(parent, offset, child, body=(), raw=None):
        frame = (site.entry, CORE_SHA, parent, f"IL_{offset:04X}", raw or child, CORE_SHA, child, TARGETS[child])
        yield (*frame, "enter")
        yield from body
        yield (*frame, "return")

    def tests(parent, offsets):
        for off in offsets:
            yield from edge(parent, off, TYPE)
            yield from edge(parent, off + 10, TYPE)
            yield from edge(parent, off + 15, EQUAL)

    def operator(parent, offset, op, ctor):
        yield from edge(parent, offset, op, edge(op, 1, ctor))

    def from_body(method):
        offsets = (5, 0x3A, 0x6F, 0xA4, 0xD9, 0x110, 0x147)
        if site.raw == "2B000131":
            yield from tests(method, offsets)
        elif site.raw == "2B000132":
            yield from tests(method, offsets[:5])
            yield from operator(method, 0xFF, LONG, U64)
        else:
            yield from tests(method, offsets[:3])
            yield from operator(method, 0x93, SHORT, U32)

    def to_body():
        yield from tests(TO_CHECKED, (5, 0x36, 0x67))
        yield from operator(TO_CHECKED, 0x7E, IMPLICIT, CTOR)

    require(site.raw in MIGRATED and 0 <= visit < 5, "unexpected Decimal.Create visit")
    yield from tests(root, (5,))
    method, raw = (FROM_CHECKED, "2B0000A6") if root == CHECKED else (FROM, "2B0000A8")
    yield from edge(root, 0x2C, method, from_body(method), raw)
    if site.raw == "2B000131":
        # The trace is anchored at constrained., six bytes before call.
        yield from edge(root, 0x36, TO_CHECKED, to_body(), "2B0000A7")


class CreateMigration(Migration):
    def __init__(self):
        self.declarations = {raw: BEFORE[token] for raw, (token, *_) in SITES.items()}
        self.controls = SITES.keys() - MIGRATED
        self.children = children
        self.sites = tuple(inventory())
        self.calls = {s.dispatch(s.opcode, s.raw): s for s in self.sites}
        self.expected = {s: VISITS.get(s.caller + "/" + s.offset[3:], 5) for s in self.sites}
        require(len(self.calls) == len(self.sites) == 1202, "wrong or duplicate Decimal.Create sites")
        require(set(VISITS) <= {s.caller + "/" + s.offset[3:] for s in self.sites}, "missing signed Type control")
        totals = Counter()
        for s, n in self.expected.items():
            totals[s.raw] += n
        expected = {raw: 5 for raw in SITES}
        expected.update({"0A0015B3": 10, "0A00003F": 7385, "0A00004D": 2977})
        require(totals == expected, "wrong Decimal.Create controls")

    def routes(self, site):
        token, _, _, family, operation = SITES[site.raw]
        old = site.dispatch(family, operation)
        new = old if site.raw in self.controls else site.dispatch("20000", token, TARGETS[token])
        return old, new

    def changes(self, counts):
        edges = self.edges(counts)
        nested = Counter()
        for (_, _, child), hits in edges.items():
            nested[child] += hits
        require(nested == {TYPE: 210, EQUAL: 105, FROM_CHECKED: 10, TO_CHECKED: 5, FROM: 5,
                           SHORT: 5, LONG: 5, IMPLICIT: 5, CTOR: 5, U32: 5, U64: 5}, "wrong nested targets")
        result = []
        for token in (CHECKED, TRUNCATING, SHORT, LONG, U32, U64):
            prior = BEFORE[token]
            matched = [s for s in self.sites if SITES[s.raw][0] == token]
            roots = [s for s in matched if s.raw in MIGRATED]
            controls = [s for s in matched if s.raw in self.controls]
            direct = sum(counts[s] for s in roots)
            # A single public Create declaration has different native operation
            # IDs per MethodSpec. Preserve the surviving floating IDs only.
            handler = "Decimal/00000038" if token == CHECKED else prior["handler_ids"]
            sites = " ".join(f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in roots)
            native = Counter()
            for s in controls:
                native[(s.raw, *SITES[s.raw][3:])] += counts[s]
            control_sites = " ".join(f"{raw}/{family}/{op}/{hits}"
                                     for (raw, family, op), hits in sorted(native.items()))
            parents = " ".join(f"{parent}/{off}/{hits}" for (parent, off, child), hits in sorted(edges.items())
                               if child == token)
            events = sum(len(tuple(self.events(s, i))) for s in roots for i in range(counts[s]))
            result.append(dict(prior, after="NATIVE+ORIGINAL" if controls else "ORIGINAL", handler_ids=handler,
                               prior_handler=prior["handler_ids"], direct=str(direct), sites=sites,
                               nested=str(nested[token]), nested_sites=parents, native_controls=str(native.total()),
                               control_sites=control_sites, events=str(events)))
        return sorted(result, key=lambda row: (row["type"], row["name"], row["signature"]))

    def classify(self, table, counts):
        delta = self.changes(counts)
        updates = {row["tokens"]: row for row in delta}
        remaining = set(BEFORE)
        tasks = defaultdict(Counter)
        for row in table:
            row["before"] = row["after"]
            token = row["tokens"]
            if row["module"] == "System.Private.CoreLib" and token in BEFORE:
                require(token in remaining and row == BEFORE[token], f"duplicate or wrong prior declaration {token}")
                remaining.remove(token)
                if token in updates:
                    row.update(after=updates[token]["after"], handler_ids=updates[token]["handler_ids"])
            require(row["after"] in FIELDS, "unknown declaration classification")
            tasks[row["task"]][row["after"]] += 1
        require(not remaining, f"missing Decimal.Create prior declarations {remaining}")
        tasks["TOTAL"] = sum(tasks.values(), Counter())
        return delta, tasks


migration = CreateMigration()


if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
