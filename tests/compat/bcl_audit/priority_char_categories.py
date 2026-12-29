"""Offline replay of Priority batch 31 for three Char classification methods.

Run from the repository root with Python 3.11+ and both real captures.
Use --input PRIOR --index BATCH30/declarations.csv --before Y30-capture
--after Y31-capture --out NEW. PRIOR contains Priority.dll, cases.tsv and
trace.tsv. Both captures include plain/audit logs, errors and both TSVs.
--verify ARCHIVE checks the compact CSVs and manifest only. The three
direct migrations have disjoint event totals. Two helper declarations
retain native calls and also have nested original calls. Do not add
those nested calls to the direct migrations' event totals.
"""
from collections import Counter

from char_categories import STRING, TARGETS, category_events
from priority_replay import INVENTORY, Migration, Site, physical, priority, require, rows, run, signed
import priority_whitespace as whitespace

UNITS = whitespace.UNITS


AUDIT = "cc08538f3dab289485ec35cc3ea5830209f2db2916d6fb64e488200c7df38ce2"
MANAGED = "80d0143b68b5340765237a9577ec3a7826599ec3872ac676dec24e851e7db6d7"
INDEX = "9efd1561a96b8845e1a753d9f50cf74fd457f788e108289e17ea75607a1c81c7"
OUTPUTS = {
    "by-task.csv": "9c7c03588615bf5a0dc3e95c9952a5f4dc7e052a34172053ce082254e39f33b1",
    "changes.csv": "94321a1304e1f8b4622bd197251610ee01f6bc511d175754bf662274ad764d07",
    "declarations.csv": "6e8edf9b99afe9968790cc32e0af62d40bb845d7a41e7717f39512cc843ebc39",
}
INFO, REFERENCE = "06003389", "06007BAF"
MIXED = {
    INFO: dict(signed.DECLARATION, task="TASK-041", type="System.Globalization.CharUnicodeInfo",
               name="GetUnicodeCategory", tokens=INFO, handler_ids="Char/0000001A",
               signature="cc=00 arity=0 required=1 (Char)->valuetype [System.Runtime]System.Globalization.UnicodeCategory"),
    REFERENCE: dict(signed.DECLARATION, task="TASK-043", type="System.Runtime.InteropServices.MemoryMarshal",
                    name="GetReference", tokens=REFERENCE, handler_ids="Binary/00140000",
                    signature="cc=10 arity=1 required=1 (valuetype [System.Runtime]System.ReadOnlySpan`1<!!0>)->!!0&"),
}
NATIVE_VISITS = {INFO: 50, REFERENCE: 5}
PRIOR_NESTED = {INFO: 0, REFERENCE: 96}


def retained_sites():
    """Select GetReference<Byte>(ReadOnlySpan<Byte>) separately from the mutable overload."""
    bindings = {}
    for key, row in MIXED.items():
        inst = "method<Byte>" if key == REFERENCE else ""
        bindings[priority.binding(row["assembly_identity"], row["type"], row["name"], row["signature"], inst)] = key
    actual = []
    for row in rows(INVENTORY):
        key = bindings.get(row["binding"])
        if key:
            require(row["opcode"] == "28" and row["entry"] == row["caller"], "wrong retained call")
            actual.append(Site(key, row["entry"], row["method"], row["site"], row["token"]))
    expected = {
        INFO: Site(INFO, "Text20Cases::Info", "060019CD", "IL_0056", "0A0047ED"),
        REFERENCE: Site(REFERENCE, "Memory24Cases::FirstOfSlice", "0600111F", "IL_0036", "2B000361"),
    }
    require(len(actual) == 2 and set(actual) == set(expected.values()), "wrong retained sites")
    return expected


def check_history(dispatch, managed, sites):
    """Audit the retained native calls and the earlier IsWhiteSpace table lookups."""
    calls = {site.dispatch("28", site.raw): site for site in sites.values()}
    visits = Counter()
    dispatch = iter(dispatch)
    for raw in dispatch:
        site = calls.get(raw)
        if site:
            op = "1005E" if site.key == INFO else "10087"
            handler = MIXED[site.key]["handler_ids"].split("/")[1]
            require(next(dispatch, None) == site.dispatch(op, handler), "wrong retained native handler")
            visits[site.key] += 1
    require(visits == NATIVE_VISITS, "wrong retained native visits")

    # The batch 25 ledger counted only the public whitespace root. Its original
    # GetReference<Byte> calls already existed before the three new predicates.
    site = whitespace.SITES[whitespace.CHAR]
    expected = [physical(row) for unit in UNITS for row in whitespace.whitespace_events(
        site.entry, site.method, site.il, site.raw, signed.IMAGE, unit) if row[6] == REFERENCE]
    require(len(expected) == 2 * PRIOR_NESTED[REFERENCE], "wrong prior GetReference inventory")
    pending = iter(expected)
    for row in managed:
        if b"\t06007BAF\t" in row or b"\t06003389\t" in row:
            require(row == next(pending, None), "wrong prior category child")
    require(next(pending, None) is None, "missing prior category child")


def declarations():
    # A shared native opcode cannot distinguish the two overloads.
    for name, (token, op) in TARGETS.items():
        for key, signature in ((token, "1 (Char)"), (STRING[name], "2 (String,Int32)")):
            yield key, dict(signed.DECLARATION, task="TASK-032", type="System.Char", name=name,
                            signature=f"cc=00 arity=0 required={signature}->Boolean",
                            tokens=key, handler_ids=f"Char/{op:08X}")


class CharCategories(Migration):
    def __init__(self):
        super().__init__(dict(declarations()), STRING.values(), lambda site: len(UNITS),
                         self.nested, self.details_for_char)
        require(len(UNITS) == 50 and sum(unit < 256 for unit in UNITS) == 26,
                "wrong Priority UTF-16 inventory")
        require(len(self.sites) == 6 and len(self.controls) == 3, "wrong category site count")
        self.by_key = {site.key: site for site in self.sites}
        self.retained = retained_sites()
        for site in self.sites:
            expected = ("CharCases::Scalars", "0600034E") if site.key in self.controls else (
                "CharCases::Units", "0600034D")
            require((site.entry, site.caller) == expected, f"wrong category caller for {site.key}")

    def replay(self, inputs, before, after, audit, managed):
        counts = super().replay(inputs, before, after, audit, managed)
        # The two streams above already preserved every unrelated route and
        # every prior managed row. Now identify the retained sides of each mix.
        with (before / "audit.tsv").open("rb") as dispatch, (before / "managed.tsv").open("rb") as prior:
            check_history(dispatch, prior, self.retained)
        return counts

    def nested(self, site, visit):
        # consumer.c evaluates the same five inputs as for IsWhiteSpace.
        # CharCases.Units visits every code unit, including both surrogate halves.
        op = self.declarations[site.key]["name"]
        call = (site.caller, site.offset, site.raw, site.key, "System.Char::" + op)
        return category_events(site.entry, call, op, UNITS[visit], signed.IMAGE)[1:-1]

    def details_for_char(self, key, counts):
        site = self.by_key[key]
        control = self.by_key[STRING[self.declarations[key]["name"]]]
        events = Counter(event[8] for visit in range(counts[site]) for event in self.nested(site, visit))
        require(set(events) == {"enter", "return", "service"} and events["enter"] == events["return"],
                "unbalanced category helper events")
        latin = sum(unit < 256 for unit in UNITS)
        return dict(returns=str(counts[site]), unwinds="0", latin1=str(latin), unicode=str(len(UNITS) - latin),
                    helper_entries=str(events["enter"]), services=str(events["service"]),
                    events=str(events.total() + 2 * counts[site]), retained_token=control.key,
                    retained_direct=str(counts[control]), prior_nested="0", new_nested="0", nested_sites="")

    def changes(self, counts):
        delta = super().changes(counts)
        for key, row in MIXED.items():
            edges = sorted((caller, offset, count) for (caller, offset, callee), count in self.edges(counts).items()
                           if callee == key)
            visits = sum(n for _, _, n in edges)
            require(visits == (72 if key == INFO else 288), "wrong nested category visits")
            sites = " ".join(f"{caller}/{offset}/{n}" for caller, offset, n in edges)
            delta.append(dict(row, after="NATIVE+ORIGINAL", prior_handler=row["handler_ids"],
                              direct="0", sites="", returns="0", unwinds="0", latin1="", unicode="",
                              helper_entries="0", services="0", events="0", retained_token=key,
                              retained_direct=str(NATIVE_VISITS[key]), prior_nested=str(PRIOR_NESTED[key]),
                              new_nested=str(visits), nested_sites=sites))
        return delta

    def classify(self, table, counts):
        delta, tasks = super().classify(table, counts)
        missing = set(MIXED)
        for row in table:
            key = row["tokens"]
            if row["module"] != "System.Private.CoreLib" or key not in MIXED:
                continue
            require(key in missing and row == MIXED[key], f"wrong nested declaration {key}")
            missing.remove(key)
            row["after"] = "NATIVE+ORIGINAL"
            for task in (row["task"], "TOTAL"):
                tasks[task]["NATIVE"] -= 1
                tasks[task]["NATIVE+ORIGINAL"] += 1
        require(not missing, f"missing nested declarations {missing}")
        return delta, tasks


MIGRATION = CharCategories()


if __name__ == "__main__":
    run(__doc__, MIGRATION, AUDIT, MANAGED, INDEX, OUTPUTS)
