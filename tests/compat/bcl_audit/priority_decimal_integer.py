"""Replay Priority batch 43, including delegate calls and native constructor controls.

From the checkout root use --input PRIOR --index Y42/declarations.csv
--before Y42-capture --after Y43-capture --out FRESH. For table integrity
alone use --verify ARCHIVE. Only paired captures establish execution.
"""
from collections import Counter
from dataclasses import dataclass

from priority_replay import (
    CORE_SHA, INVENTORY, SITE_HASH, Migration, Site, digest, priority, require, rows, run, signed,
)


AUDIT = "4e5205d2d3f5343a8fd893bfcb848c776ade7d9fdcc325711b346f75243c6d42"
MANAGED = "f4ab7e7e6847d2514e3a6bdf2484f6d4fbd1840b819c348a6ff03e12ec5baab5"
INDEX = "bdca4d86c819e25ee077adee4323670a8087724ee5a85fc30da0273097a002c8"
OUTPUTS = {
    "by-task.csv": "2ad2947f39886aa5e1adfb04b83847b7a75afae018bdffff9f96dda4b755092c",
    "changes.csv": "66dd12a8df68c01f942e91d78a90d2d1b5a0ceaee1a282a5225380f7c201374f",
    "declarations.csv": "e7d5c58474e1bd4bec5ba81dd9ecc9fd72e8558150e03cdd7d877a29254c91e9",
}
IMPLICIT = "060003D5"
CTOR = "06000388"
COMMON = dict(signed.DECLARATION, type="System.Decimal", handler_ids="Decimal/00000000")
DECLARATIONS = {
    IMPLICIT: dict(COMMON, name="op_Implicit", tokens=IMPLICIT,
                   signature="cc=00 arity=0 required=1 (Int32)->valuetype [System.Runtime]System.Decimal"),
    CTOR: dict(COMMON, name=".ctor", tokens=CTOR, kind="constructor",
               signature="cc=20 arity=0 required=1 (Int32)->Void"),
}
# Five Priority inputs per entry. Selectors and projections revisit a helper.
# ConvertOverflow reaches the constructor only for three of those inputs.
HELPER_VISITS = {
    "AsyncQuery32Cases::MaybeMoneyProjection": 52,
    "AsyncQuery32Cases::MaybeMoneySelector": 56,
    "AsyncQuery32Cases::MoneyProjection": 80,
    "AsyncQuery32Cases::MoneySelector": 80,
    "ParallelNumber32Cases::Money": 160,
    "ParallelNumber32Cases::Price": 112,
}


@dataclass(frozen=True)
class DecimalSite(Site):
    source: str
    opcode: str

    def dispatch(self, code, operand, owner=None):
        return super().dispatch(code, operand, owner or self.source)


def inventory():
    require(digest(INVENTORY) == SITE_HASH, "wrong Priority site inventory")
    identities = {priority.binding(d["assembly_identity"], d["type"], d["name"], d["signature"], ""): token
                  for token, d in DECLARATIONS.items()}
    for row in rows(INVENTORY):
        token = identities.get(row["binding"])
        if token:
            yield DecimalSite(token, row["entry"], row["method"], row["site"], row["token"],
                              row["caller"], row["opcode"])


def visits(site):
    if site.entry != site.source:
        return HELPER_VISITS[site.entry]
    if (site.caller, site.offset) == ("060006CD", "IL_0009"):
        return 3
    return 5


def children(site, visit):
    frame = (site.entry, CORE_SHA, IMPLICIT, "IL_0001", CTOR, CORE_SHA, CTOR, "System.Decimal::.ctor")
    yield (*frame, "enter")
    yield (*frame, "return")


class DecimalMigration(Migration):
    def __init__(self):
        # A direct-only inventory would lose the distinction between a delegate
        # MethodDef and the Priority entry through which it was reached.
        self.declarations = DECLARATIONS
        self.identities = {("System.Private.CoreLib", key): key for key in self.declarations}
        self.controls = frozenset({CTOR})
        self.children = children
        self.details = None
        self.sites = tuple(inventory())
        self.calls = {s.dispatch(s.opcode, s.raw): s for s in self.sites}
        self.expected = {s: visits(s) for s in self.sites}
        require(len(self.calls) == len(self.sites) == 80, "wrong or duplicate Decimal sites")
        require(Counter((s.key, s.opcode, s.raw) for s in self.sites) == {
            (IMPLICIT, "28", "0A000599"): 24,
            (CTOR, "28", "0A00024F"): 4,
            (CTOR, "73", "0A00024F"): 52,
        }, "wrong Decimal call signatures")
        require(sum(n for s, n in self.expected.items() if s.key == IMPLICIT) == 630 and
                sum(n for s, n in self.expected.items() if s.key == CTOR) == 428, "wrong Decimal visits")

    def changes(self, counts):
        require(self.edges(counts) == {(IMPLICIT, "IL_0001", CTOR): 630}, "unexpected constructor edge")
        result = []
        for key, declaration in self.declarations.items():
            matched = [s for s in self.sites if s.key == key]
            # Different entries can reuse a single physical MethodDef and offset.
            sites = " ".join(f"{s.entry}/{s.caller}/{s.offset}/{s.opcode}/{s.raw}/{counts[s]}" for s in matched)
            native = key == CTOR
            total = sum(counts[s] for s in matched)
            result.append(dict(declaration, after="NATIVE+ORIGINAL" if native else "ORIGINAL",
                               handler_ids=declaration["handler_ids"] if native else "",
                               prior_handler=declaration["handler_ids"], direct="0" if native else str(total),
                               sites=sites, nested="630" if native else "0",
                               nested_site=IMPLICIT + "/IL_0001" if native else "",
                               native_controls=str(total) if native else "0", events="0" if native else str(4 * total)))
        return sorted(result, key=lambda r: r["name"])

    def classify(self, table, counts):
        delta, tasks = super().classify(table, counts)
        # The direct controls keep their handler. The same declaration is now
        # also executed from op_Implicit's newobj on a private value receiver.
        ctor, = (row for row in table if (row["module"], row["tokens"]) == ("System.Private.CoreLib", CTOR))
        ctor["after"] = "NATIVE+ORIGINAL"
        for task in (ctor["task"], "TOTAL"):
            tasks[task]["NATIVE"] -= 1
            tasks[task][ctor["after"]] += 1
        return delta, tasks


migration = DecimalMigration()


if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
