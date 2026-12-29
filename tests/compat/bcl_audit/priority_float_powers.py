"""Replay batch 29 of the fixed .NET 10.0.14 Priority audit.

From the checkout root with Python 3.11+ run --input PRIOR --index W28/declarations.csv
--before W28b-capture --after W29-capture --out FRESH. PRIOR contains Priority.dll,
cases.tsv and trace.tsv. Supply plain and audit logs, error streams, audit.tsv
and managed.tsv for both captures. --verify ARCHIVE only checks compact tables.
Two direct IsPow2 roots first expose four nested public PopCount declarations.
A failed replay exits nonzero without publishing FRESH.
"""
from collections import Counter
from struct import pack

from float_powers import INPUTS, POWERS, power_children
from priority_replay import Migration, Site, inventory, require, run, signed


AUDIT = "a1854bafd5aaeab4fc1db889e3fcf97b8b373c18e7fe0d7edb6ce33d2352cd80"
MANAGED = "459e513a3c15fa4d3396a0ddf7658aad91f7815f3d97eb2fcf74666a2dd2296a"
INDEX = "b3c443f70755d0869800b03d8071c3050b8dce7fefa636dae07411c2e718aa4d"
# Projection only. The paired stream comparison establishes actual visits.
OUTPUTS = {
    "by-task.csv": "20648ee504455304c2114a0f718b10f8d8e6e0b02be0b6df8677d52db8528958",
    "changes.csv": "cafbb8b9817e8bc5f39799ec5bb646e245a60256cd4ba59f7addf5e401a2b84e",
    "declarations.csv": "39993cca1f823c6eddf6a3a574e1b99af4b8133e5b6504f8103f5a6f2d0c4940",
}


def declaration(kind):
    token, handler, _, _ = POWERS[kind]
    return dict(signed.DECLARATION, type="System." + kind, name="IsPow2", tokens=token,
                signature=f"cc=00 arity=0 required=1 ({kind})->Boolean",
                handler_ids="MathScalar/" + handler)


def sample(kind, visit):
    """Recover operand bits only, in the order of Math21Cases' ten iterations."""
    require(0 <= visit < 10 * len(INPUTS), "unexpected classification visit")
    case, index = divmod(visit, 10)
    single = kind == "Single"
    if index == 0:
        # The IL embeds a negative quiet NaN constant in this build.
        return 0xFFC00000 if single else 0xFFF8000000000000
    if index == 3:
        return 1  # Single.Epsilon or Double.Epsilon
    values = {1: float("inf"), 2: -float("inf"), 4: -0.0, 5: 0.25,
              6: -3, 7: 0, 8: 16, 9: INPUTS[case]}
    return int.from_bytes(pack("<f" if single else "<d", values[index]), "little")


def children(site, visit):
    return power_children(site.entry, site.key, sample(site.key, visit))


def details(kind, counts):
    site, = (s for s in counts if s.key == kind)
    events = Counter()
    for visit in range(counts[site]):
        for row in children(site, visit):
            events[row[7].split("::")[-1], row[-1]] += 1
    # Nested PopCount edges are attributed separately from the direct migrations.
    fallback = "<PopCount>g__SoftwareFallback|" + ("22_0" if kind == "Single" else "23_0")
    require(events["BitCast", "service"] == 50 and
            events["ExtractBiasedExponentFromBits", "enter"] == 22 and
            events["ExtractTrailingSignificandFromBits", "enter"] == 22 and
            events["PopCount", "enter"] == 10 and
            events["get_IsSupported", "service"] == events[fallback, "enter"] == 5,
            "unexpected nested power paths")
    return dict(bit_casts=str(events["BitCast", "service"]),
                exponent_reads=str(events["ExtractBiasedExponentFromBits", "enter"]),
                significand_reads=str(events["ExtractTrailingSignificandFromBits", "enter"]),
                popcnt_checks=str(events["get_IsSupported", "service"]),
                software_calls=str(events[fallback, "enter"]),
                events=str(events.total() + 2 * counts[site]))


# The signed prior index identifies one overloaded BitOperations method with
# no direct site. For the other three, a native control and an IL child both
# execute in this batch. Do not count the same declaration twice.
NESTED = {
    # MethodDef: (owner, argument, result, prior handler, parent, call site)
    "06002809": ("UInt32", "UInt32", "UInt32", "00003009", "06001DCB", "IL_001F"),
    "0600289A": ("UInt64", "UInt64", "UInt64", "0000300B", "06001243", "IL_0020"),
    "06002CFD": ("Numerics.BitOperations", "UInt32", "Int32", "", "06002809", "IL_0001"),
    "06002CFE": ("Numerics.BitOperations", "UInt64", "Int32", "0000300B", "0600289A", "IL_0001"),
}


def popcount(token):
    owner, argument, result, handler, _, _ = NESTED[token]
    prior = "NATIVE" if handler else "UNKNOWN"
    return dict(signed.DECLARATION, type="System." + owner, name="PopCount", tokens=token,
                signature=f"cc=00 arity=0 required=1 ({argument})->{result}",
                before=prior, after=prior, handler_ids="MathScalar/" + handler if handler else "")


class PowerMigration(Migration):
    def __init__(self):
        controls = {token: popcount(token) for token, fields in NESTED.items() if fields[3]}
        declarations = {kind: declaration(kind) for kind in POWERS} | controls
        super().__init__(declarations, controls, lambda site: len(INPUTS) * (1 if site.key in controls else 10),
                         children, details)
        require(set(self.sites) == {
            Site("Single", "Math21Cases::SingleClassification", "06001086", "IL_011C", "0A002E0D"),
            Site("Double", "Math21Cases::DoubleClassification", "06001083", "IL_0134", "0A002DCE"),
            Site("06002CFE", "Math21Cases::Bits64", "0600107F", "IL_0031", "0A002D82"),
            Site("06002809", "Numeric23Cases::BitsUInt32", "0600135C", "IL_0016", "0A0037A8"),
            Site("0600289A", "Numeric23Cases::BitsUInt64", "06001360", "IL_0022", "0A0037CA"),
        }, "wrong IsPow2 or PopCount inventory")
        require(not list(inventory({"06002CFD": popcount("06002CFD")})), "unexpected UInt32 direct site")

    def changes(self, counts):
        delta = super().changes(counts)
        for row in delta:
            row.update(nested="0", nested_site="", native_controls="0")
        edges = self.edges(counts)
        for token, (_, _, _, handler, parent, offset) in NESTED.items():
            prior = popcount(token)
            hits = [(caller, site, n) for (caller, site, child), n in edges.items() if child == token]
            require(hits == [(parent, offset, len(INPUTS))], "unexpected PopCount source or visits")
            controls = [s for s in self.sites if s.key == token]
            sites = " ".join(f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in controls)
            # 'events' counts whole migrated trees on their roots only.
            delta.append(dict(prior, after="NATIVE+ORIGINAL" if handler else "ORIGINAL",
                              prior_handler=prior["handler_ids"], direct="0", sites=sites, bit_casts="0",
                              exponent_reads="0", significand_reads="0", popcnt_checks="0", software_calls="0",
                              events="0", nested=str(hits[0][2]), nested_site=parent + "/" + offset,
                              native_controls=str(sum(counts[s] for s in controls))))
        return sorted(delta, key=lambda row: (row["type"], row["name"], row["signature"]))

    def classify(self, table, counts):
        nested = [r for r in table if r["module"] == "System.Private.CoreLib" and r["tokens"] in NESTED]
        require(len(nested) == len(NESTED) and {r["tokens"]: r for r in nested} ==
                {token: popcount(token) for token in NESTED}, "missing, duplicate or wrong PopCount signature")
        delta, tasks = super().classify(table, counts)
        changes = {row["tokens"]: row["after"] for row in delta}
        for row in nested:
            row["after"] = changes[row["tokens"]]
            for task in (row["task"], "TOTAL"):
                tasks[task][row["before"]] -= 1
                tasks[task][row["after"]] += 1
        return delta, tasks


migration = PowerMigration()


if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
