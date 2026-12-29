"""Replay Priority batch 23 from .NET 10.0.14 plain/audit captures.

Run from the checkout root with --input PRIOR --index BATCH22/declarations.csv
--before CAPTURE22 --after CAPTURE23 --out FRESH. PRIOR holds Priority.dll,
cases.tsv and trace.tsv. Captures include plain/audit logs and errors, audit.tsv
and managed.tsv. --verify DIRECTORY only checks the compact tables and hashes.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
from struct import pack
import tempfile

from decimal_cases import INPUTS
from magnitude_cases import ROOTS, magnitude_children
from priority_extrema import CORE_SHA, check_capture, preserved
from priority_product import digest, ledger, parse_events, prior_root, require, rows, signed


AUDIT = "7e2ae3645109f69a145712a748b3fa62cff492f21c3133fac8598f6266c1b56d"
MANAGED = "6e218e5f37abe365f01fc6436cc471c744dc4eb6a8c5ba7c18b5f06fd13c2250"
INDEX = "9d71bf906db3e9285f42742650aa3eebe84def7b7c1ec5435cb2755bdd177a64"
OUTPUTS = {
    "by-task.csv": "c0ab6edab3706c529d9194fe34e114258ddfe7967ca32bda3c6c2f85855b60ed",
    "changes.csv": "5b3eebb7db9baad5fa89a84f65290af20b1e6b0d56ad853ab587c93afae9f788",
    "declarations.csv": "e2ad13314037b42cea8e55728090d25cede72de0a32b9b9cdaa6d5e5bc476fa1",
}


@dataclass(frozen=True)
class Site:
    entry: str
    caller: str
    offset: str
    raw: str
    key: str
    position: int

    @property
    def target(self):
        _, owner, name = self.key.split("_")
        return f"System.{owner}::{name}"

    def dispatch(self, code, operand, target=None):
        return (f"{target or self.entry}\t{self.offset}\t{code}\t{operand}\t"
                f"{self.entry}\t{self.caller}\n").encode()

    def events(self, value):
        # Same MemberRef, different physical argument pairs at the two Math
        # sites. The pinned trace visits each offset in INPUTS order.
        a = (value & 7) * 0.03125 + 0.125
        if self.position < 2:
            pair = (a, -a) if self.position == 0 else (-a, a)
        elif self.key.endswith("Number"):
            pair = (a, float("nan")) if self.position == 2 else (float("nan"), -a)
        else:
            pair = (a, -0.25)
        fmt = "<f" if self.key.startswith("S_") else "<d"
        left, right = (int.from_bytes(pack(fmt, x), "little") for x in pair)
        root = [self.entry, signed.IMAGE, self.caller, self.offset, self.raw,
                CORE_SHA, ROOTS[self.key][0], self.target]
        yield root + ["enter"]
        yield from magnitude_children(self.entry, self.key, left, right)
        yield root + ["return"]


def sites():
    # Physical Priority MemberRefs. Math and Double (MathF and Single) shared
    # old handlers but dispatch to different CoreLib definitions.
    groups = (
        ("Decimal20Cases::DoubleMagnitude", "060006FF", "D_Math",
         ("0082", "0099", "00B7", "00D5"), ("1666", "1667", "1666", "1667")),
        ("Decimal20Cases::SingleMagnitude", "06000704", "S_MathF",
         ("0066", "0079", "008F", "00A5"), ("168E", "168F", "168E", "168F")),
        ("Math21Cases::DoubleBounds", "06001082", "D_Double",
         ("008C", "00A5", "00C5", "00E6"), ("2DAF", "2DB0", "2DB1", "2DB2")),
        ("Math21Cases::SingleBounds", "06001085", "S_Single",
         ("0070", "0085", "009D", "00B6"), ("2DEF", "2DF0", "2DF1", "2DF2")),
    )
    for entry, caller, stem, offsets, operands in groups:
        for n, (offset, operand) in enumerate(zip(offsets, operands, strict=True)):
            name = "MaxMagnitude" if n % 2 else "MinMagnitude"
            if n >= 2 and stem in ("D_Double", "S_Single"):
                name += "Number"
            yield Site(entry, caller, "IL_" + offset, "0A00" + operand, stem + "_" + name, n)


SITES = tuple(sites())
CALLS = {site.dispatch("28", site.raw): site for site in SITES}
EXPECTED = {site: len(INPUTS) for site in SITES}


def compare(left, right, prior, current):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            site, pending = pending, None
            token, handler = ROOTS[site.key]
            require(old == site.dispatch("100E5", handler), f"wrong prior MathScalar at {line}")
            require(new == site.dispatch("20000", token, site.target), f"wrong Magnitude target at {line}")
            require(counts[site] < len(INPUTS), f"extra visit at {line}")
            for event in site.events(INPUTS[counts[site]]):
                raw = ("\t".join(event) + "\n").encode()
                require(next(current, None) == raw, f"wrong {site.key} event at dispatch {line}: {event[3:]}")
            counts[site] += 1
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and counts == EXPECTED, "missing or duplicate Magnitude call")
    require(next(history, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def declaration(key):
    tag, owner, name = key.split("_")
    scalar = "Double" if tag == "D" else "Single"
    token, handler = ROOTS[key]
    return dict(signed.DECLARATION, type="System." + owner, name=name, tokens=token,
                signature=f"cc=00 arity=0 required=2 ({scalar},{scalar})->{scalar}",
                handler_ids="MathScalar/" + handler)


def changes(counts):
    require(counts == EXPECTED, "wrong Magnitude coverage")
    result = []
    for key in ROOTS:
        row = declaration(key)
        matched = [site for site in SITES if site.key == key]
        require(matched, f"missing physical call for {key}")
        direct = sum(counts[s] for s in matched)
        # Count only forwarding edges between moved declarations. The two
        # Math sites and the forwarded calls share a single declaration.
        tag, owner, name = key.split("_")
        forwarded = ""
        if owner in ("Double", "Single") and not name.endswith("Number"):
            bridge = "Math" if tag == "D" else "MathF"
            forwarded = ROOTS[f"{tag}_{bridge}_{name}"][0]
        result.append(dict(row, after="ORIGINAL", handler_ids="", prior_handler=row["handler_ids"],
                           direct=str(direct), sites=" ".join(
                               f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in matched),
                           nested_target=forwarded, nested_site="IL_0002" if forwarded else "",
                           nested_count=str(direct) if forwarded else "0"))
    return sorted(result, key=lambda row: (row["type"], row["name"]))


def classify(table, counts):
    delta = changes(counts)
    remaining = {ROOTS[key][0]: declaration(key) for key in ROOTS}
    relevant = set(remaining)
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in relevant:
            require(row == remaining.pop(token, None), f"duplicate or wrong Magnitude declaration {token}")
            row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(not remaining, "missing Magnitude declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current)


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch 22 declarations")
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
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong Magnitude changes")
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
        print("PASS batch 23 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch 22 declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    delta = changes(counts)
    forwards = sum(int(row["nested_count"]) for row in delta)
    print(f"PASS batch 23 Priority: {counts.total()} roots, {forwards} forwards, {len(delta)} declarations")


if __name__ == "__main__":
    main()
