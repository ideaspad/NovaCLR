"""Replay Priority batch 32 for the fixed Windows x64 .NET 10.0.14 inputs.

From the checkout root run with Python 3.11+, --input PRIOR --index
Y31/declarations.csv --before Y31-capture --after Y32-capture --out FRESH.
Both captures require plain and audit logs, error streams, audit.tsv and
managed.tsv. --verify ARCHIVE checks compact tables without running hosts.
"""
from collections import Counter

from integer_bits_cases import BITS, TARGETS, declaration, events
from priority_replay import CORE_SHA, Migration, physical, require, run, signed


AUDIT = "eca223c78cda34759db8e68ff85fb0e072b631d85c71d5b9f8284735224b2627"
MANAGED = "ebef255547d81537fe3d231f116585217f9c6dc253ecb95a27729dfcfbce479c"
INDEX = "6e8edf9b99afe9968790cc32e0af62d40bb845d7a41e7717f39512cc843ebc39"
OUTPUTS = {
    "by-task.csv": "c335f064fd4ae4494edb81e894e2845263de4c54c9a8bdd945ee6137d0c07c01",
    "changes.csv": "f193befc1b4894ae157dc183188b1cf313bec97c805be5b54f3f6c7a8bcfc1ef",
    "declarations.csv": "beaa95923a1a36ffa9b48662f873e222ea0cca6bdcc32976bb8418dfaab25332",
}


def inventory():
    for prefix, spec in TARGETS.items():
        scalar, _, operation, _, _, member_ref = spec
        token, member, _, (code, handler) = declaration(prefix, spec)
        owner = member.split("::")[0]
        arguments = [scalar, "Int32"] if operation.startswith("Rotate") else [scalar]
        result = "Int32" if owner == BITS else "Boolean" if operation.startswith("Is") else scalar
        signature = f"cc=00 arity=0 required={len(arguments)} ({','.join(arguments)})->{result}"
        family = {"10057": "NativeInteger", "100E5": "MathScalar"}[code]
        row = dict(signed.DECLARATION, task="TASK-026" if family == "NativeInteger" else "TASK-034",
                   type=owner, name=operation, signature=signature,
                   tokens=token, handler_ids=family + "/" + handler)
        yield token, row, f"0A{member_ref:06X}"


ROOTS = {token: row for token, row, _ in inventory()}
OPERANDS = {token: raw for token, _, raw in inventory()}

# Five wrappers enter the UInt32 overload at distinct internal sites.
# Separate x64 fixtures still exercise an IntegerOp intrinsic for direct
# calls to this signature. They have no bearing on the fixed Priority group.
NESTED = dict(signed.DECLARATION, type=BITS, name="PopCount", tokens="06002CFD",
              signature="cc=00 arity=0 required=1 (UInt32)->Int32",
              before="ORIGINAL", after="ORIGINAL", handler_ids="")
# Batch 29 already observed these three definitions through Single/Double.IsPow2.
MIXED = frozenset(("06002809", "0600289A", "06002CFE"))


def previous_popcounts():
    # Match both the wrapper and BitOperations frames. One visit per input
    # reaches this path through the two subnormal IsPow2 branches.
    for kind, caller, offset, target in (("Single", "06001DCB", "IL_001F", "06002809"),
                                         ("Double", "06001243", "IL_0020", "0600289A")):
        entry = f"Math21Cases::{kind}Classification"
        frame = [entry, CORE_SHA, caller, offset, target, CORE_SHA, target, ROOTS[target]["type"] + "::PopCount"]
        for row in events(frame):
            if row[7].endswith("::PopCount"):
                yield physical(row)


def check_prior(stream):
    expected = Counter({line: 5 for line in previous_popcounts()})
    actual = Counter(line for line in stream if b"::PopCount\t" in line)
    require(len(expected) == 8 and actual == expected, "wrong prior nested PopCount visits")


def children(site, _visit):
    target = ROOTS[site.key]
    root = [site.entry, signed.IMAGE, site.caller, site.offset, site.raw,
            CORE_SHA, site.key, target["type"] + "::" + target["name"]]
    return events(root)[1:-1]


class IntegerBits(Migration):
    def __init__(self):
        super().__init__(ROOTS, set(), lambda site: 5, children, self.details_for)
        # A direct site used the recorded native handler before this migration.
        # Its declaration can also have existing nested CoreLib observations.
        for token in MIXED:
            self.declarations[token].update(before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL")
        require(len(ROOTS) == 21 and len(self.sites) == 23, "wrong bit operation inventory")
        require(all(OPERANDS[site.key] == site.raw for site in self.sites), "wrong bit operation MemberRef")
        self.services = Counter((e[2], e[3], e[6]) for site, count in self.expected.items()
                                for visit in range(count) for e in children(site, visit) if e[8] == "service")
        require(self.services == {("06002CFD", "IL_0000", "06007841"): 25,
                                  ("06002CFE", "IL_0000", "06007843"): 40}, "wrong POPCNT capability probes")

    def replay(self, inputs, before, after, audit, managed):
        counts = super().replay(inputs, before, after, audit, managed)
        with (before / "managed.tsv").open("rb") as stream:
            check_prior(stream)
        return counts

    def details_for(self, token, counts):
        # Attribute each enter to its immediate parent. The support probes
        # are VM services, distinct from the software fallback method bodies.
        edges = self.edges(counts)
        incoming = sorted((parent, site, n) for (parent, site, child), n in edges.items() if child == token)
        outgoing = sorted((site, child, n) for (parent, site, child), n in edges.items() if parent == token)
        services = sorted((site, child, n) for (parent, site, child), n in self.services.items() if parent == token)
        return dict(prior_nested="5" if token in MIXED else "0",
                    nested=str(sum(n for _, _, n in incoming)),
                    incoming=" ".join(f"{parent}/{site}/{n}" for parent, site, n in incoming),
                    outgoing=" ".join(f"{site}/{child}/{n}" for site, child, n in outgoing),
                    services=" ".join(f"{site}/{child}/{n}" for site, child, n in services))

    def classify(self, table, counts):
        changes, tasks = super().classify(table, counts)
        control = [row for row in table if row["module"] == NESTED["module"] and row["tokens"] == NESTED["tokens"]]
        require(control == [NESTED], "wrong nested UInt32 PopCount declaration")
        require(self.details_for(NESTED["tokens"], counts)["nested"] == "25", "missing UInt32 PopCount calls")
        return changes, tasks


MIGRATION = IntegerBits()


if __name__ == "__main__":
    run(__doc__, MIGRATION, AUDIT, MANAGED, INDEX, OUTPUTS)
