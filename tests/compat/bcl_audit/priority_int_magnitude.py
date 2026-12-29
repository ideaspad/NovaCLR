"""Replay the fixed Priority signed integer magnitude migration, batch 22.

From the checkout root with Python 3.11+ use --input PRIOR --index R21/declarations.csv
--before R21-capture --after U22-capture --out FRESH. Each capture requires plain
and audit logs, empty errors, audit.tsv and managed.tsv. Use --verify ARCHIVE
for compact checks only. Neither mode runs a host or establishes general coverage.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import Site, check_capture, preserved
from priority_product import CORE_SHA, digest, ledger, parse_events, prior_root, require, rows, signed


AUDIT = "c57e2303d58fa10eaa48ded5ec1265bb94595b4ebcbe9df011d4b8aa1a2c2c2f"
MANAGED = "a04707b220b0f1167c49e53ae31cc09e8dccd10aa475c8ff9144382ead9a6a9b"
INDEX = "9f64fd42e09c637a3e476777a088f3de84af6638714b153d8a5887dc43f186ef"
# Independent projection from the pinned R21 index. Only replay establishes
# that the public calls and the two signed tie branches actually ran.
OUTPUTS = {
    "by-task.csv": "11fa1021c4968b97a00394d426f701100f46d14f3c38117c74d12d9784d03628",
    "changes.csv": "c9c1d13cf8bb97a3a034aef84446cd0512e56670883ad33898275139e7863d63",
    "declarations.csv": "9d71bf906db3e9285f42742650aa3eebe84def7b7c1ec5435cb2755bdd177a64",
}


@dataclass(frozen=True)
class Magnitude(Site):
    child: str = ""

    @property
    def entry(self):
        if self.scalar == "IntPtr":
            return "NativeIntegerCases::Magnitudes"
        if self.caller == "06001362":
            return "Numeric23Cases::Extremes"
        return "Numeric23Cases::Compare" + self.scalar

    @property
    def moved(self):
        return self.scalar != "IntPtr"

    def events(self):
        enter, leave = super().events()
        yield enter
        if self.child:
            row = (self.entry, CORE_SHA, self.token, "IL_002B", self.child, CORE_SHA,
                   self.child, f"System.{self.scalar}::IsNegative")
            for kind in ("enter", "return"):
                yield ("\t".join((*row, kind)) + "\n").encode()
        yield leave

    def declaration(self):
        row = super().declaration()
        if not self.moved:
            row.update(task="TASK-026", handler_ids="NativeInteger/" + self.handler)
        return row

    def evidence(self, count):
        return f"{self.caller}/{self.offset}/{self.raw}/{count}"


# The same MemberRef is called from Compare and Extremes with different
# branch behavior. Only the two narrow ties call IsNegative in this corpus.
SITES = (
    Magnitude("SByte", "MaxMagnitude", "06001D66", "00001F04", "06001353", "IL_006B", "0A00375E"),
    Magnitude("SByte", "MinMagnitude", "06001D68", "00002004", "06001353", "IL_0076", "0A00375F"),
    Magnitude("Int16", "MaxMagnitude", "06001632", "00001F06", "06001357", "IL_006B", "0A003780"),
    Magnitude("Int16", "MinMagnitude", "06001634", "00002006", "06001357", "IL_0076", "0A003781"),
    Magnitude("Int32", "MaxMagnitude", "060016C4", "00001F08", "0600135B", "IL_0069", "0A0037A2"),
    Magnitude("Int32", "MinMagnitude", "060016C6", "00002008", "0600135B", "IL_0074", "0A0037A3"),
    Magnitude("Int64", "MaxMagnitude", "06001756", "00001F0A", "0600135F", "IL_007C", "0A0037C4"),
    Magnitude("Int64", "MinMagnitude", "06001758", "0000200A", "0600135F", "IL_0088", "0A0037C5"),
    Magnitude("SByte", "MinMagnitude", "06001D68", "00002004", "06001362", "IL_008C", "0A00375F", "06001D5D"),
    Magnitude("Int16", "MaxMagnitude", "06001632", "00001F06", "06001362", "IL_0095", "0A003780", "06001629"),
    Magnitude("Int32", "MaxMagnitude", "060016C4", "00001F08", "06001362", "IL_00A9", "0A0037A2"),
    Magnitude("Int64", "MinMagnitude", "06001758", "0000200A", "06001362", "IL_00BF", "0A0037C5"),
    Magnitude("IntPtr", "MaxMagnitude", "060018A4", "00000018", "06001293", "IL_0006", "0A0035C6"),
    Magnitude("IntPtr", "MinMagnitude", "060018A6", "0000001A", "06001293", "IL_000F", "0A0035C7"),
)
CALLS = {site.dispatch("28", site.raw): site for site in SITES}
EXPECTED = {site: 5 for site in SITES}


def compare(left, right, prior, current):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            site, pending = pending, None
            opcode = "100E5" if site.moved else "10057"
            require(old == site.dispatch(opcode, site.handler), f"wrong prior magnitude handler at {line}")
            if site.moved:
                require(new == site.dispatch("20000", site.token, site.target), f"wrong magnitude IL target at {line}")
                for event in site.events():
                    require(next(current, None) == event, f"wrong magnitude or IsNegative event at {line}")
            else:
                require(new == old, f"IntPtr control changed at {line}")
            counts[site] += 1
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and counts == EXPECTED, "missing or duplicated magnitude or control site")
    require(next(history, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current)


def changes(counts):
    require(counts == EXPECTED, "wrong integer magnitude coverage")
    grouped = defaultdict(list)
    for site in SITES:
        if site.moved:
            grouped[site.token].append(site)
    delta = []
    for _, group in sorted(grouped.items()):
        old = group[0].declaration()
        require(all(site.declaration() == old for site in group), "conflicting magnitude identities")
        nested = [site for site in group if site.child]
        delta.append(dict(old, after="ORIGINAL", handler_ids="", prior_handler=old["handler_ids"],
                          direct=str(sum(counts[s] for s in group)),
                          sites=" ".join(s.evidence(counts[s]) for s in group),
                          nested_target=nested[0].child if nested else "", nested_site="IL_002B" if nested else "",
                          nested_count=str(sum(counts[s] for s in nested)),
                          nested_callers=" ".join(s.evidence(counts[s]) for s in nested)))
    return delta


def classify(table, counts):
    delta = changes(counts)
    promoted = {item["tokens"] for item in delta}
    expected = {site.token: site.declaration() for site in SITES}
    # These nested methods already ran in a prior batch. Keep their state
    # and verify their physical identity instead of counting them again.
    for site in SITES:
        if site.child:
            expected[site.child] = dict(signed.DECLARATION, type=f"System.{site.scalar}", name="IsNegative",
                                        signature=f"cc=00 arity=0 required=1 ({site.scalar})->Boolean",
                                        tokens=site.child, before="ORIGINAL", after="ORIGINAL", handler_ids="")
    seen = set()
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in expected:
            require(token not in seen and row == expected[token], f"duplicate or wrong magnitude declaration {token}")
            seen.add(token)
            if token in promoted:
                row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(len(promoted) == 8 and seen == expected.keys(), "missing magnitude, IsNegative or IntPtr declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch twenty-one declarations")
    table = list(rows(index))
    delta, tasks = classify(table, counts)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(delta[0]), delta)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": c.total(), **{k: c[k] for k in fields}}
                  for task, c in sorted(tasks.items())))
    with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)


def verify(folder):
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong integer magnitude changes")
    manifest = "".join(f"{sha}  {name}\n" for name, sha in OUTPUTS.items()).encode()
    require((folder / "outputs.sha256").read_bytes() == manifest, "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in (*keys, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify:
        if any(values):
            parser.error("--verify is a separate mode")
        verify(args.verify)
        print("PASS batch twenty-two compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch twenty-one declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch twenty-two Priority, 60 roots, 10 nested calls, 10 IntPtr controls, 8 declarations")


if __name__ == "__main__":
    main()
