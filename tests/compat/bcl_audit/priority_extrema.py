"""Replay Priority batch eighteen from frozen .NET 10.0.14 captures.

From the checkout root run with --input PRIOR --index ROTATE/declarations.csv
--before Q17 --after Q18 --out FRESH. PRIOR holds Priority.dll, cases.tsv and
trace.tsv. Each capture needs audit.tsv, managed.tsv, and plain/audit logs
and errors. --native P16 checks the original ten call sites independently.
--verify DIRECTORY checks only the compact tables and their manifest.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_product import CORE_SHA, digest, ledger, parse_events, prior_root, require, rows, signed


# Frozen batch-sixteen site inventory, then the independent rotation baseline.
P16 = ("40026e634b86f7024503bbff66aa78ca42c29e2d6e254a8d8a6ea3e796d75335",
       "83416aa743861b80f3fe74a340e820fdded936cc29a61d7d129e3b9406fb36fe")
AUDIT = "0166909cf35d869345f8ff6e420e0634ad6e90c72d77fcbe7fe078714b030574"
MANAGED = "f430a9de8466314dc30be3c19efdef0d9b9759fe5fe7fc5d389e159faad113e4"
INDEX = "cd0a961a4447fccabb0892bee7fa00e208b5c04cfbfabbcdc4cc4b81eb0dcf5d"
# Derived from the pinned declarations and the four allowed changes. Matching
# this projection alone does not establish that the IL ran.
OUTPUTS = {
    "by-task.csv": "5e21bf162e85657dd7c9195d0ae7d3684d6ebafac5f1597d549731fa83abc8df",
    "changes.csv": "0e340d403dfd3eb7133b95e67849e2b8becbb55271ee03d606b5c8b88d3ee052",
    "declarations.csv": "80122351f1b22b5c93bed507d1018b5f17a51d30203d84080f62d3d2b25e6999",
}


@dataclass(frozen=True)
class Site:
    scalar: str
    name: str
    token: str
    handler: str
    caller: str
    offset: str
    raw: str

    @property
    def moved(self):
        return self.name in ("MinNative", "MaxNative")

    @property
    def entry(self):
        if self.name.endswith("Number"):
            return f"Math21Cases::{self.scalar}Bounds"
        return f"Numeric23Cases::{self.scalar}Interpolation"

    @property
    def target(self):
        return f"System.{self.scalar}::{self.name}"

    def dispatch(self, opcode, operand, owner=None):
        return (f"{owner or self.entry}\t{self.offset}\t{opcode}\t{operand}\t"
                f"{self.entry}\t{self.caller}\n").encode()

    def events(self):
        for event in ("enter", "return"):
            yield ("\t".join((self.entry, signed.IMAGE, self.caller, self.offset, self.raw,
                              CORE_SHA, self.token, self.target, event)) + "\n").encode()

    def declaration(self):
        arity = 3 if self.name == "ClampNative" else 2
        args = ",".join([self.scalar] * arity)
        return dict(signed.DECLARATION, type="System." + self.scalar, name=self.name, tokens=self.token,
                    signature=f"cc=00 arity=0 required={arity} ({args})->{self.scalar}",
                    handler_ids="MathScalar/" + self.handler)


SITES = (
    Site("Double", "MaxNative", "0600128B", "00005D0D", "06001369", "IL_00B0", "0A003807"),
    Site("Double", "MinNative", "0600128E", "00005C0D", "06001369", "IL_0092", "0A003806"),
    Site("Single", "MaxNative", "06001E13", "00005D0C", "06001366", "IL_0080", "0A0037F0"),
    Site("Single", "MinNative", "06001E16", "00005C0C", "06001366", "IL_006A", "0A0037EF"),
    Site("Double", "ClampNative", "06001288", "00005E0D", "06001369", "IL_0074", "0A003805"),
    Site("Single", "ClampNative", "06001E10", "00005E0C", "06001366", "IL_0054", "0A0037EE"),
    Site("Double", "MaxNumber", "0600128C", "0000440D", "06001082", "IL_0127", "0A002DB4"),
    Site("Double", "MinNumber", "0600128F", "0000450D", "06001082", "IL_0107", "0A002DB3"),
    Site("Single", "MaxNumber", "06001E14", "0000440C", "06001085", "IL_00E7", "0A002DF4"),
    Site("Single", "MinNumber", "06001E17", "0000450C", "06001085", "IL_00CF", "0A002DF3"),
)
CALLS = {site.dispatch("28", site.raw): site for site in SITES}
EXPECTED = {site: 5 for site in SITES}


def preserved(prior, current):
    # parse_events consumes precisely one old root at each dispatch. Match
    # every original physical row here, including suspension and resumption
    # boundaries that would otherwise be absent from the parsed root.
    for number, line in enumerate(prior, 1):
        require(next(current, None) == line, f"previous managed row {number} changed")
        yield line.decode("utf8")


def compare(left, right, prior, current):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            site, pending = pending, None
            require(old == site.dispatch("100E5", site.handler), f"wrong prior MathScalar handler at {line}")
            if site.moved:
                require(new == site.dispatch("20000", site.token, site.target), f"wrong IL target at {line}")
                for event in site.events():
                    require(next(current, None) == event, f"wrong managed leaf at dispatch {line}")
            else:
                require(new == old, f"native control changed at {line}")
            counts[site] += 1
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and counts == EXPECTED, "missing or duplicate extrema call")
    require(next(history, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def check_capture(folder, expected=None):
    for program in ("plain", "audit"):
        require(digest(folder / f"{program}.log") == signed.RESULT and
                not (folder / f"{program}.err").stat().st_size, f"wrong {program} results in {folder}")
    if expected:
        require((digest(folder / "audit.tsv"), digest(folder / "managed.tsv")) == expected,
                f"wrong baseline in {folder}")


def inventory(folder):
    check_capture(folder, P16)
    counts = Counter()
    with (folder / "audit.tsv").open("rb") as stream:
        for line in stream:
            site = CALLS.get(line)
            if site:
                require(next(stream, None) == site.dispatch("100E5", site.handler), "wrong prior handler")
                counts[site] += 1
    require(counts == EXPECTED, "wrong batch-sixteen extrema coverage")
    for site in SITES:
        print(site.entry, site.caller, site.offset, site.raw, site.token, site.target,
              "MathScalar/" + site.handler, counts[site], sep="\t")


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current)


def changes(counts):
    require(counts == EXPECTED, "wrong extrema coverage")
    return [dict(site.declaration(), after="ORIGINAL", handler_ids="", prior_handler="MathScalar/" + site.handler,
                 direct=str(counts[site]), sites=f"{site.caller}/{site.offset}/{site.raw}/{counts[site]}")
            for site in SITES if site.moved]


def classify(table, counts):
    delta = changes(counts)
    tasks = defaultdict(Counter)
    wanted = {site.token: site for site in SITES}
    seen = set()
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in wanted:
            site = wanted[token]
            require(token not in seen and row == site.declaration(), f"wrong extrema declaration {token}")
            seen.add(token)
            if site.moved:
                row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(seen == set(wanted), "missing extrema declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-seventeen declarations")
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
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong extrema changes")
    manifest = (folder / "outputs.sha256").read_text(encoding="utf8").splitlines()
    require(manifest == [f"{sha}  {name}" for name, sha in OUTPUTS.items()], "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in keys:
        parser.add_argument("--" + key, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--native", type=Path)
    mode.add_argument("--verify", type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify or args.native:
        if any(values):
            parser.error("inventory and compact verification are separate modes")
        if args.native:
            inventory(args.native)
        else:
            verify(args.verify)
            print("PASS batch eighteen compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-seventeen declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch eighteen Priority, 20 extrema leaves, 30 native controls, 4 declarations")


if __name__ == "__main__":
    main()
