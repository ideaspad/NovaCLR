"""Replay direct BitOperations.IsPow2, native IsPow2 and signed native magnitude calls.

From the checkout root run with Python 3.11+, --input PRIOR --index
Y38/declarations.csv --before Y38c-capture --after Y39-capture --out NEW. Both captures
contain the plain and audit host logs, audit.tsv and managed.tsv. Use --verify
ARCHIVE only to verify the compact tables.
"""
from collections import Counter

from integer_power_cases import BITS, TARGETS, children, declaration
from priority_replay import CORE_SHA, Migration, physical, require, run, signed


AUDIT = "21bd9d45df4392f20091dc8640988ebc8271ba25747abb4a16af911275e67f49"
MANAGED = "79492212a7a7bd5a02ed75627ddf12d784552e93c206c3882ac282e486f3bdd3"
INDEX = "cfa7e15db8ee6a312ffa8f70bd57623c3155d282f62b1002a5f590342fa280e8"
OUTPUTS = {
    "by-task.csv": "b7010bb68be1aa560b1b39ad0a73695aca3fd97a6a27dd0ba622d00c99d9fd07",
    "changes.csv": "67748866fe9c900a279cf40189a2a26e5ee4043e3289d749e7e4df1a1c574c3a",
    "declarations.csv": "486198191742cbb02cdc0d3ac95656591ed22883d5c09c6ab8dd7cac958bb112",
}


def inventory():
    for prefix, spec in TARGETS.items():
        scalar, _, operation, _, _, raw = spec
        token, member, _, (code, handler) = declaration(prefix, spec)
        arguments = [scalar] if operation == "IsPow2" else [scalar, scalar]
        result = "Boolean" if operation == "IsPow2" else scalar
        signature = f"cc=00 arity=0 required={len(arguments)} ({','.join(arguments)})->{result}"
        family = {"10057": "NativeInteger", "100E5": "MathScalar"}[code]
        row = dict(signed.DECLARATION, task="TASK-026" if family == "NativeInteger" else "TASK-034",
                   type=member.split("::")[0], name=operation, signature=signature,
                   tokens=token, handler_ids=family + "/" + handler)
        yield token, row, f"0A{raw:06X}"


ROOTS = {token: row for token, row, _ in inventory()}
OPERANDS = {token: raw for token, _, raw in inventory()}
# These two methods are already ORIGINAL in the locked Priority group.
UNCHANGED = {
    "06002CED": dict(signed.DECLARATION, type=BITS, name="IsPow2", tokens="06002CED",
                     signature="cc=00 arity=0 required=1 (UInt32)->Boolean",
                     before="ORIGINAL", after="ORIGINAL", handler_ids=""),
    "0600189B": dict(signed.DECLARATION, type="System.IntPtr", name="IsNegative", tokens="0600189B",
                     signature="cc=00 arity=0 required=1 (IntPtr)->Boolean", task="TASK-026",
                     before="ORIGINAL", after="ORIGINAL", handler_ids=""),
}
# Numeric23Cases wrappers observed these definitions before the direct calls
# were migrated. UInt32 occurs only as a nested callee in this Priority group.
PREVIOUS = {
    "06002CEC": (("SByte", "06001D30"), ("Int16", "060015FC"), ("Int32", "0600168E")),
    "06002CED": (("Byte", "06000DB2"), ("UInt16", "06002783"), ("UInt32", "06002814")),
    "06002CEE": (("Int64", "06001720"),),
    "06002CEF": (("UInt64", "060028A5"),),
}
MIXED = PREVIOUS.keys() & ROOTS.keys()


def previous_frames():
    for token, wrappers in PREVIOUS.items():
        for kind, wrapper in wrappers:
            frame = [f"Numeric23Cases::Bits{kind}", CORE_SHA, wrapper, "IL_0001", token,
                     CORE_SHA, token, BITS + "::IsPow2"]
            yield physical(frame + ["enter"])
            yield physical(frame + ["return"])


def check_prior(stream):
    expected = Counter({line: 5 for line in previous_frames()})
    actual = Counter(line for line in stream if b"\tSystem.Numerics.BitOperations::IsPow2\t" in line)
    require(len(expected) == 16 and actual == expected, "wrong prior BitOperations.IsPow2 frames")


def descendants(site, visit):
    # Magnitudes compares x with 1 and -1. The equal-magnitude branch
    # reaches IntPtr.IsNegative for inputs 1 and -1, in that order.
    return children(site.entry, site.key, visit in (1, 2))


class IntegerPower(Migration):
    def __init__(self):
        super().__init__(ROOTS, set(), lambda site: 5, descendants, self.details_for)
        for token in MIXED:
            self.declarations[token].update(before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL")
        require(len(ROOTS) == 9 and len(self.sites) == 9, "wrong power inventory")
        require(all(OPERANDS[site.key] == site.raw for site in self.sites), "wrong power MemberRef")
        require(self.edges(self.expected) == {("06001870", "IL_0001", "06002CF0"): 5,
                                              ("060029FC", "IL_0001", "06002CF1"): 5,
                                              ("060018A4", "IL_002D", "0600189B"): 2,
                                              ("060018A6", "IL_002D", "0600189B"): 2},
                "wrong native power or magnitude edges")

    def replay(self, inputs, before, after, audit, managed):
        counts = super().replay(inputs, before, after, audit, managed)
        with (before / "managed.tsv").open("rb") as stream:
            check_prior(stream)
        return counts

    def details_for(self, token, counts):
        edges = self.edges(counts)
        incoming = sorted((parent, site, n) for (parent, site, child), n in edges.items() if child == token)
        outgoing = sorted((site, child, n) for (parent, site, child), n in edges.items() if parent == token)
        return dict(prior_nested=str(5 * len(PREVIOUS.get(token, ()))),
                    nested=str(sum(n for _, _, n in incoming)),
                    incoming=" ".join(f"{parent}/{site}/{n}" for parent, site, n in incoming),
                    outgoing=" ".join(f"{site}/{child}/{n}" for site, child, n in outgoing))

    def classify(self, table, counts):
        changes, tasks = super().classify(table, counts)
        for token, row in UNCHANGED.items():
            control = [r for r in table if r["module"] == row["module"] and r["tokens"] == token]
            require(control == [row], "wrong preserved declaration " + token)
        return changes, tasks


MIGRATION = IntegerPower()


if __name__ == "__main__":
    run(__doc__, MIGRATION, AUDIT, MANAGED, INDEX, OUTPUTS)
