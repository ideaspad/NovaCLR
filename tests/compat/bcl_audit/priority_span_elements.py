"""Replay the two single-element Span constructors in Priority batch 40.

From the checkout root with Python 3.11+, supply --input PRIOR --index Y39/declarations.csv
--before Y39-capture --after Y40-capture --out NEW. Both captures must include
audit.tsv, managed.tsv, plain/audit logs and errors. --verify DIR checks the
compact tables only. The raw streams are needed to establish execution.
"""
from collections import Counter
from dataclasses import dataclass

from priority_replay import (INVENTORY, SITE_HASH, Migration, Site, digest, physical,
                             priority, require, rows, run, signed)
from span_element_cases import DEFS, OLD, RO, RW, events


AUDIT = "28d0c4b472fd5977d3461d6b98f3cff684ead4845fb61a59b9722c67320e9d14"
MANAGED = "fe3960afcf5256c8f966fb582fd1fdaef871fb80f8ece4940891ff3a5a82c1f4"
INDEX = "486198191742cbb02cdc0d3ac95656591ed22883d5c09c6ab8dd7cac958bb112"
OUTPUTS = {
    "by-task.csv": "bcf9c93d0f28adbbf21c730a427070ccb452cff17733c99aedb00a568bb7ccc0",
    "changes.csv": "48790bc1c4819d57389c365d147292e575210920bb26e0cc8139c75a2784ab03",
    "declarations.csv": "578f2eae5407a9e57ca6ac34627e36a0ba0de7ddeafbbddb4c94c85f659d1769",
}
# Closed MemberRef, declaring type, element, physical sites and entry/site pairs.
CLOSED = {
    "0A0042AB": (RW, "Byte", 2, 3),
    "0A0042AC": (RO, "Byte", 3, 4),
    "0A0042B8": (RW, "Int32", 3, 3),
    "0A0042B9": (RO, "Int32", 2, 2),
}


def declaration(owner):
    return dict(signed.DECLARATION, task="TASK-031", type=owner, name=".ctor", kind="constructor",
                signature="cc=20 arity=0 required=1 (!0&)->Void", tokens=DEFS[owner],
                handler_ids="SpanOperation/00000047")


@dataclass(frozen=True)
class ConstructorSite(Site):
    source: str


def inventory():
    require(digest(INVENTORY) == SITE_HASH, "wrong Priority inventory")
    bindings = {}
    for raw, (owner, element, _, _) in CLOSED.items():
        row = declaration(owner)
        closed = f"valuetype [System.Runtime]{owner}<{element}>"
        key = priority.binding(row["assembly_identity"], owner, ".ctor", row["signature"], closed)
        require(key not in bindings, "duplicate closed constructor")
        bindings[key] = raw
    for row in rows(INVENTORY):
        raw = bindings.get(row["binding"])
        if not raw:
            require(row["token"] not in CLOSED, "wrong constructor binding")
            continue
        require(row["opcode"] == "73" and row["token"] == raw, "wrong constructor opcode or token")
        yield ConstructorSite(CLOSED[raw][0], row["entry"], row["method"], row["site"], raw, row["caller"])


class Constructors(Migration):
    # Two helper sites execute from both LocalElement and ManagedElement.
    # Preserve the physical caller and the active entry independently.
    def __init__(self):
        self.declarations = {owner: declaration(owner) for owner in DEFS}
        self.identities = {(d["module"], d["tokens"]): key for key, d in self.declarations.items()}
        self.controls = frozenset()
        self.sites = tuple(inventory())
        self.calls = {s.dispatch("73", s.raw, s.source): s for s in self.sites}
        self.expected = Counter({s: 5 for s in self.sites})
        require(len(self.calls) == len(self.sites) == 12 and len({s.entry for s in self.sites}) == 5,
                "wrong constructor entry inventory")
        require(len({(s.caller, s.offset) for s in self.sites}) == 10, "wrong physical site count")
        for raw, (_, _, count, pairs) in CLOSED.items():
            group = [s for s in self.sites if s.raw == raw]
            require(len(group) == pairs and len({(s.caller, s.offset) for s in group}) == count,
                    "wrong closed site count for " + raw)

    def routes(self, site):
        return (site.dispatch(*OLD, site.source),
                site.dispatch("20000", DEFS[site.key], site.key + "::.ctor"))

    @staticmethod
    def children(site, visit):
        return list(events(site.entry, signed.IMAGE, site.caller, site.offset, site.raw, site.key))[1:-1]

    def changes(self, counts):
        changes = super().changes(counts)
        for row in changes:
            physical_counts = Counter()
            for site in self.sites:
                if site.key == row["type"]:
                    physical_counts[site.caller, site.offset, site.raw] += counts[site]
            row["sites"] = " ".join(f"{caller}/{offset}/{raw}/{n}"
                                    for (caller, offset, raw), n in physical_counts.items())
        return changes

    def details(self, owner, counts):
        group = [s for s in self.sites if s.key == owner]
        visits = sum(counts[site] for site in group)
        require(visits == 30, "wrong constructor total")
        paths = " ".join(f"{s.entry}/{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in group)
        return dict(physical_sites=str(len({(s.caller, s.offset) for s in group})),
                    element_types="Byte Int32", entries=paths, returns=str(visits),
                    unsafe_as_ref=str(visits if owner == RO else 0),
                    events=str(visits * (3 if owner == RO else 2)))


if __name__ == "__main__":
    run(__doc__, Constructors(), AUDIT, MANAGED, INDEX, OUTPUTS)
