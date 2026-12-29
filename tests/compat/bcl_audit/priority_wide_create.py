"""Replay Priority batch 47. Read the physical Y46 and Y47 captures in lockstep.

Use --input PRIOR --index Y46/declarations.csv --before Y46-capture
--after Y47-capture --out FRESH. --verify ARCHIVE checks the saved tables.
"""
from collections import Counter, defaultdict
import csv
from itertools import zip_longest

from priority_decimal_create import BEFORE as PREVIOUS, TYPE, EQUAL, VISITS
from priority_decimal_integer import DecimalSite
from priority_replay import (
    CORE_SHA, FIELDS, INVENTORY, SITE_HASH, Migration, digest, parse_events, physical, preserved,
    prior_root, priority, require, rows, run, signed,
)

AUDIT = "8815d140da2832ea6c9568ed358fe81d5f458f106b98eab8e92d123daba60469"
MANAGED = "cd8de8af661f4369faf50e6e6424efe1a9ad87a2a08843c4205f5af280432077"
INDEX = "5fbae7c70dc8eb7c2e7d2f74a634d72739c7088b1eef9703e736de4e0554fb9b"
OUTPUTS = {
    "by-task.csv": "e1090fcd261e77211d73596cdd1876000035cb0dfbeadd1345847d56cabaad4c",
    "changes.csv": "20a469f30b9924768d2f16f65498ba35931787157b6652df319ebb369a6db154",
    "declarations.csv": "bc45df9fe34d4252a4763f93fdaeb279501ac651eef6350c488c29f6b7c537ad",
}

SIGNED, UNSIGNED = "System.Int128", "System.UInt128"
ICTOR, UCTOR, MINIMUM = "0600177C", "06002900", "0600296D"
RAISE, EXCEPTION = "06002464", "06001C2F"
# MethodSpec -> owner, MethodDef, operation, closed source, prior native id.
ROOTS = {
    "2B000341": (SIGNED, "060017F6", "Checked", "Int64", "820A7D85"),
    "2B000342": (SIGNED, "060017F7", "Saturating", "UInt64", "820B7E85"),
    "2B000343": (SIGNED, "060017F8", "Truncating", "Int32", "82087F85"),
    "2B000344": (UNSIGNED, "06002980", "Saturating", "Int64", "830A7E85"),
    "2B000345": (UNSIGNED, "06002981", "Truncating", "Int32", "83087F85"),
    "2B000346": (UNSIGNED, "0600297F", "Checked", "Int32", "83087D85"),
}
# Physical MemberRef -> target, expected native family, number of visits.
# The two wide constructors have both call and newobj sites.
CONTROLS = {
    "0A00003F": (TYPE, "10052", 7385),
    "0A00004D": (EQUAL, "100B1", 2977),
    "0A000DCF": (EXCEPTION, "1001B", 6),
    "0A00540B": (ICTOR, "100C7", 10),
    "0A00540E": (UCTOR, "100C7", 10),
    "0A00385F": (MINIMUM, "100C7", 12),
    "0A0016AD": ("060017B9", "100C7", 186),
    "0A0016BE": ("060017BA", "100C7", 10),
    "0A0016C0": ("060017BF", "100C7", 30),
    "0A0016D7": ("0600293A", "100C7", 60),
    "0A0016D8": ("0600293B", "100C7", 5),
    "0A0016DB": ("0600293C", "100C7", 5),
    # Different IntPtr overloads can share a native integer operation.
    "0A0053FE": ("060017BB", "100C7", 5),
    "0A0053FF": ("060017C0", "100C7", 5),
    "0A005404": ("0600293E", "100C7", 5),
}
EXTRA_VISITS = {
    "060009A3/000A": 1,
    "060013A7/0019": 3, "060013A6/0019": 3,
    "060013AF/0027": 1, "060013AE/0027": 1,
}
# Reference MethodDefs were read from the locked Microsoft implementation.
OPERATORS = {
    "060017B9": (SIGNED, "op_Implicit", "Int32", "00010810"),
    "060017BA": (SIGNED, "op_Implicit", "Int64", "00010A10"),
    "060017BF": (SIGNED, "op_Implicit", "UInt64", "00010B10"),
    "0600293A": (UNSIGNED, "op_Explicit", "Int32", "00010811"),
    "0600293B": (UNSIGNED, "op_CheckedExplicit", "Int32", "00030811"),
    "0600293C": (UNSIGNED, "op_Explicit", "Int64", "00010A11"),
    "060017BB": (SIGNED, "op_Implicit", "IntPtr", "00010A10"),
    "060017C0": (SIGNED, "op_Implicit", "UIntPtr", "00010B10"),
    "0600293E": (UNSIGNED, "op_Explicit", "IntPtr", "00010A11"),
}


def declaration(owner, token, kind, name, signature, native):
    return dict(signed.DECLARATION, type=owner, tokens=token, kind=kind, name=name,
                signature=signature, handler_ids=native)


def constructor(owner, token, native):
    return declaration(owner, token, "constructor", ".ctor",
                       "cc=20 arity=0 required=2 (UInt64,UInt64)->Void", "Decimal/" + native)


def result(owner):
    return "valuetype [System.Runtime]" + owner


BEFORE = {
    TYPE: PREVIOUS[TYPE], EQUAL: PREVIOUS[EQUAL],
    EXCEPTION: dict(signed.DECLARATION, task="TASK-030", type="System.OverflowException",
                    tokens=EXCEPTION, kind="constructor", name=".ctor",
                    signature="cc=20 arity=0 required=0 ()->Void", handler_ids="ExceptionCtor/00000000"),
    ICTOR: constructor(SIGNED, ICTOR, "000C002E"),
    UCTOR: constructor(UNSIGNED, UCTOR, "0004002E"),
    MINIMUM: declaration(UNSIGNED, MINIMUM, "property", "MinValue",
                         "cc=08 arity=0 required=0 ()->" + result(UNSIGNED), "Decimal/00040003"),
}
for owner, token, mode, source, native in ROOTS.values():
    BEFORE[token] = declaration(owner, token, "method", "Create" + mode,
                                "cc=10 arity=1 required=1 (!!0)->" + result(owner), "MathScalar/" + native)
for token, (owner, name, source, native) in OPERATORS.items():
    BEFORE[token] = declaration(owner, token, "method", name,
                                f"cc=00 arity=0 required=1 ({source})->" + result(owner), "Decimal/" + native)

# Original helper MethodDefs and MethodSpecs for each closed root.
# A missing To edge means the earlier From call succeeded.
FROM = {
    "2B000341": ("06001810", "2B000312"),
    "2B000342": ("06001812", "2B000314"),
    "2B000343": ("06001814", "2B000316"),
    "2B000344": ("0600299B", "2B000618"),
    "2B000345": ("0600299D", "2B00061A"),
    "2B000346": ("06002999", "2B000616"),
}
TO = {
    "2B000342": ("060028E7", "2B000315"),
    "2B000344": ("06001762", "2B000619"),
    "2B000345": ("060016D1", "2B00061B"),
    "2B000346": ("060016CF", "2B000617"),
}
TARGETS = {key: row["type"] + "::" + row["name"] for key, row in BEFORE.items()}
TARGETS[MINIMUM] = UNSIGNED + "::get_MinValue"
TARGETS[RAISE] = "System.ThrowHelper::ThrowOverflowException"
for raw, (owner, _, mode, source, _) in ROOTS.items():
    TARGETS[FROM[raw][0]] = owner + "::TryConvertFrom" + mode
    if raw in TO:
        TARGETS[TO[raw][0]] = f"System.{source}::System.Numerics.INumberBase<System.{source}>.TryConvertTo{mode}"

# Offsets of the equality tests along the corresponding TryConvertFrom/To arm.
SIGNED_TESTS = (0x14, 0x49, 0x7E, 0xB3, 0xE8, 0x11F, 0x156, 0x18D)
UNSIGNED_TESTS = (0x14, 0x49, 0x7E, 0xC7, 0xFC, 0x133, 0x16A)
TESTS = {
    "06001810": SIGNED_TESTS[:5],
    "06001812": SIGNED_TESTS,
    "06001814": SIGNED_TESTS[:4],
    "06002999": SIGNED_TESTS[:7],
    "0600299B": UNSIGNED_TESTS,
    "0600299D": UNSIGNED_TESTS,
    "060016CF": (0x14, 0x45, 0x76, 0xAB, 0xDC, 0x10F, 0x142),
    "060016D1": (0x14, 0x45, 0x76, 0xAB, 0xDC, 0x10E, 0x141),
    "06001762": (0x14, 0x5D, 0xA6, 0xDB, 0x124, 0x167, 0x1A2),
    "060028E7": (0x14, 0x46, 0x7B, 0xBC, 0xFD, 0x146),
}
# Helper IL offset, selected operator, operator newobj offset, constructor.
OPERANDS = {
    "2B000341": (0xFF, "060017BA", 7, ICTOR),
    "2B000342": (0x14E, "060017BF", 3, ICTOR),
    "2B000343": (0xC8, "060017B9", 8, ICTOR),
    "2B000344": (0x1AF, "0600293C", 7, UCTOR),
    "2B000345": (0x149, "0600293A", 8, UCTOR),
    "2B000346": (0x14A, "0600293B", 0xD, UCTOR),
}


def inventory():
    require(digest(INVENTORY) == SITE_HASH, "wrong Priority site inventory")
    identities = {}
    for raw in (*ROOTS, *CONTROLS):
        token = ROOTS[raw][1] if raw in ROOTS else CONTROLS[raw][0]
        row = BEFORE[token]
        name, signature = row["name"], row["signature"]
        if token == MINIMUM:
            name = "get_MinValue"
            signature = signature.replace("cc=08", "cc=00")
        args = f"method<{ROOTS[raw][3]}>" if raw in ROOTS else ""
        key = priority.binding(row["assembly_identity"], row["type"], name, signature, args)
        require(key not in identities, f"duplicate wide signature {raw}")
        identities[key] = raw
    for row in rows(INVENTORY):
        if row["binding"] not in identities:
            continue
        raw = identities[row["binding"]]
        modes = ("73", "28") if raw in ("0A00540B", "0A00540E") else ("73",) if raw == "0A000DCF" else ("28",)
        require(row["token"] == raw and row["opcode"] in modes, "wrong wide conversion site")
        yield DecimalSite(raw, row["entry"], row["method"], row["site"], raw, row["caller"], row["opcode"])


def overflows(raw, visit):
    return raw == "2B000346" and visit in (2, 3)


def children(site, visit):
    raw = site.raw
    require(raw in ROOTS and 0 <= visit < 5, "invalid wide conversion visit")
    root = ROOTS[raw][1]
    fault = overflows(raw, visit)

    def edge(parent, at, child, body=(), operand=None, unwind=False):
        row = (site.entry, CORE_SHA, parent, f"IL_{at:04X}", operand or child, CORE_SHA, child, TARGETS[child])
        yield (*row, "enter")
        yield from body
        yield (*row, "unwind" if unwind else "return")

    def tests(parent, offsets):
        for off in offsets:
            yield from edge(parent, off - 15, TYPE)
            yield from edge(parent, off - 5, TYPE)
            yield from edge(parent, off, EQUAL)

    def overflow():
        yield (site.entry, CORE_SHA, RAISE, "IL_0000", EXCEPTION, CORE_SHA, EXCEPTION, TARGETS[EXCEPTION], "service")
        yield (site.entry, CORE_SHA, RAISE, "IL_0005", "00000000", CORE_SHA, RAISE, TARGETS[RAISE], "throw")

    def arm(method, convert):
        yield from tests(method, TESTS[method])
        if not convert:
            return
        at, op, newobj, ctor = OPERANDS[raw]
        # The Int64 saturating arm uses get_MinValue for x <= 0.
        if raw == "2B000344" and visit in (0, 2, 3):
            at, op, newobj = 0x1B6, MINIMUM, 4
        nested = edge(op, 4, RAISE, overflow(), unwind=True) if fault else edge(op, newobj, ctor)
        yield from edge(method, at, op, nested, unwind=fault)

    yield from tests(root, (0x14,))
    method, spec = FROM[raw]
    yield from edge(root, 0x2C, method, arm(method, raw not in TO), spec)
    if raw in TO:
        method, spec = TO[raw]
        yield from edge(root, 0x36, method, arm(method, True), spec, fault)


class WideMigration(Migration):
    def __init__(self):
        self.controls = set(CONTROLS)
        self.children = children
        self.sites = tuple(inventory())
        self.calls = {s.dispatch(s.opcode, s.raw): s for s in self.sites}
        visits = {**VISITS, **EXTRA_VISITS}
        self.expected = Counter({s: visits.get(s.caller + "/" + s.offset[3:], 5) for s in self.sites})
        require(len(self.sites) == len(self.calls) == 1271, "wrong wide call inventory")
        require(visits.keys() <= {s.caller + "/" + s.offset[3:] for s in self.sites}, "lost wide control")
        actual = Counter()
        for site, hits in self.expected.items():
            actual[site.raw] += hits
        expected = {raw: data[2] for raw, data in CONTROLS.items()}
        expected.update(dict.fromkeys(ROOTS, 5))
        require(actual == expected, "wrong wide control count")

    def routes(self, site, visit):
        if site.raw in CONTROLS:
            token, family, _ = CONTROLS[site.raw]
            route = site.dispatch(family, BEFORE[token]["handler_ids"].split("/")[1])
            return route, route
        _, target, _, _, op = ROOTS[site.raw]
        status = "20001" if overflows(site.raw, visit) else "20000"
        return site.dispatch("100E5", op), site.dispatch(status, target, TARGETS[target])

    def events(self, site, visit):
        if site.raw in CONTROLS:
            return
        token = ROOTS[site.raw][1]
        frame = [site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, token, TARGETS[token]]
        exit_kind = "unwind" if overflows(site.raw, visit) else "return"
        events = [frame + ["enter"], *map(list, children(site, visit)), frame + [exit_kind]]
        require(len(list(parse_events(events))) == 1, "invalid wide transfer tree")
        yield from map(physical, events)

    def compare(self, left, right, prior, current):
        # The same physical call site returns on three inputs and unwinds
        # on two. Check each dispatch status before consuming its new tree.
        current = iter(current)
        history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
        seen = Counter()
        pending = None
        for number, (old, new) in enumerate(zip_longest(left, right), 1):
            require(old and new, f"dispatch length changed at {number}")
            if pending is not None:
                site, pending = pending, None
                visit = seen[site]
                require(visit < self.expected[site], f"duplicate wide visit at {number}")
                require((old, new) == self.routes(site, visit), f"wrong wide dispatch at {number}")
                for event in self.events(site, visit):
                    require(next(current, None) == event, f"wrong {site.key} tree at {number}")
                seen[site] += 1
                continue
            require(old == new, f"unrelated dispatch changed at {number}")
            pending = self.calls.get(old)
            if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
                for _ in prior_root(history, signed.IMAGE):
                    pass
        require(not pending and seen == self.expected, "missing or duplicate wide site")
        require(next(history, None) is None and next(current, None) is None, "extra managed roots")
        return seen

    def changes(self, counts):
        edges = self.edges(counts)
        nested = Counter()
        for (_, _, token), hits in edges.items():
            nested[token] += hits
        require(nested[TYPE] == 710 and nested[EQUAL] == 355 and nested[RAISE] == 2 and
                not nested[EXCEPTION] and nested[ICTOR] == 15 and nested[UCTOR] == 13 and
                nested[MINIMUM] == 3 and nested.total() == 1175, "wrong wide child counts")
        result = []
        for token, row in BEFORE.items():
            if row["task"] != "TASK-034":
                continue
            roots = [s for s in self.sites if s.raw in ROOTS and ROOTS[s.raw][1] == token]
            if not roots and not nested[token]:
                continue
            native = Counter()
            for s in self.sites:
                if s.raw in CONTROLS and CONTROLS[s.raw][0] == token:
                    native[s.raw, s.opcode, CONTROLS[s.raw][1], row["handler_ids"].split("/")[1]] += counts[s]
            sites = " ".join(f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in roots)
            controls = " ".join("/".join(key) + f"/{hits}" for key, hits in sorted(native.items()))
            parents = " ".join(f"{m}/{at}/{hits}" for (m, at, c), hits in sorted(edges.items()) if c == token)
            events = Counter(event.split(b"\t")[-1].strip() for s in roots for i in range(counts[s])
                             for event in self.events(s, i))
            result.append(dict(row, after="NATIVE+ORIGINAL" if native else "ORIGINAL",
                               handler_ids=row["handler_ids"] if native else "", prior_handler=row["handler_ids"],
                               direct=str(sum(counts[s] for s in roots)), sites=sites, nested=str(nested[token]),
                               nested_sites=parents, native_controls=str(native.total()), control_sites=controls,
                               services=str(events[b"service"]), throws=str(events[b"throw"]),
                               unwinds=str(events[b"unwind"]), events=str(events.total())))
        require(len(result) == 15 and sum(int(r["events"]) for r in result) == 2414, "wrong wide changes")
        return sorted(result, key=lambda r: (r["type"], r["name"], r["signature"]))

    def classify(self, table, counts):
        delta = self.changes(counts)
        changes = {r["tokens"]: r for r in delta}
        remaining = set(BEFORE)
        tasks = defaultdict(Counter)
        for row in table:
            row["before"] = row["after"]
            token = row["tokens"]
            if row["module"] == "System.Private.CoreLib" and token in BEFORE:
                require(token in remaining and row == BEFORE[token], f"wrong prior declaration {token}")
                remaining.remove(token)
                if token in changes:
                    row.update(after=changes[token]["after"], handler_ids=changes[token]["handler_ids"])
            require(row["after"] in FIELDS, "unknown wide classification")
            tasks[row["task"]][row["after"]] += 1
        require(not remaining, f"missing wide declarations {remaining}")
        tasks["TOTAL"] = sum(tasks.values(), Counter())
        return delta, tasks


migration = WideMigration()

if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
