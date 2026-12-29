"""Audit the fixed Priority Char sites and replay batch sixteen offline.

Run from the checkout root with Python 3.11+. Use --native O32 for the frozen
batch-fourteen inventory, --verify DIRECTORY for compact tables, or:
  --input PRIOR --index PRODUCT/declarations.csv
  --before P15 --after P16 --out FRESH
PRIOR contains Priority.dll, cases.tsv and trace.tsv. Each capture contains the
plain/audit host logs and errors, audit.tsv and managed.tsv. Pass --previous O32
as well to replay batch fifteen from its prior captures.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from hashlib import sha256
from itertools import zip_longest
from pathlib import Path
import tempfile

import priority_product as product
from priority_product import (CORE_SHA, LinkedFrame, digest, ledger, parse_events,
                              prior_root, require, rows, signed)


# Measured on the completed batch-fifteen captures, checked against batch fourteen.
AUDIT = "3c08c83e4f6f9873eb3a6a8b84ca36c0f235d260f701ec7e70c455bdb61e1450"
MANAGED = "4784792f28455b8eb88fd9f6cd4b63912ee7faf1d4e7caa0291e29429ecd0a4c"
INDEX = product.OUTPUTS["declarations.csv"]
# Table expectations derived from the pinned batch-fifteen projection and the
# two permitted declaration changes. These are not evidence of a host run.
OUTPUTS = {
    "by-task.csv": "eb26f6b374396c03d03314faf8fe1a9ba3ed94403b68bc4fcc7e1df23efaf65b",
    "changes.csv": "9d76cdbc85f2a832076aa665f2a8464a182ccc89501c3b72d64bd89d17a02267",
    "declarations.csv": "5784d648b66b3368ed6f4343424397cbb27ff9c7f300bbe31de099defa823ddc",
}


@dataclass(frozen=True)
class Comparison:
    name: str
    result: str
    argument: str
    token: str
    handler: str

    def declaration(self):
        signature = f"cc=20 arity=0 required=1 ({self.argument})->{self.result}"
        return dict(signed.DECLARATION, task="TASK-032", type="System.Char", name=self.name,
                    signature=signature, tokens=self.token, handler_ids="CharInstance/" + self.handler)


# MemberRef signatures in the frozen Priority.dll and MethodDefs in the
# corresponding CoreLib. Only the Char overloads have leaf IL bodies.
MEMBERS = {
    "0A000983": Comparison("CompareTo", "Int32", "Char", "06000E1F", "00000023"),
    "0A000984": Comparison("CompareTo", "Int32", "Object", "06000E1E", "00000024"),
    "0A000985": Comparison("Equals", "Boolean", "Char", "06000E1D", "00000025"),
    "0A000986": Comparison("Equals", "Boolean", "Object", "06000E1C", "00000026"),
}


@dataclass(frozen=True)
class Site:
    entry: str
    caller: str
    offset: str
    raw: str

    def dispatch(self, opcode, operand, owner=None):
        return (f"{owner or self.entry}\t{self.offset}\t{opcode}\t{operand}\t"
                f"{self.entry}\t{self.caller}\n").encode()

    def frame(self):
        member = MEMBERS[self.raw]
        row = (self.entry, signed.IMAGE, self.caller, self.offset, self.raw, CORE_SHA,
               member.token, "System.Char::" + member.name)
        return LinkedFrame(row, "return", ())

    def change(self, count):
        old = MEMBERS[self.raw].declaration()
        return dict(old, after="ORIGINAL", handler_ids="", prior_handler=old["handler_ids"],
                    direct=str(count), sites=f"{self.caller}/{self.offset}/{self.raw}/{count}")


SITES = (
    Site("CharSpanCases::Character", "06000359", "IL_001B", "0A000983"),
    Site("CharSpanCases::Character", "06000359", "IL_0023", "0A000984"),
    Site("CharSpanCases::Character", "06000359", "IL_002D", "0A000985"),
    Site("CharSpanCases::Character", "06000359", "IL_0039", "0A000986"),
    Site("CharSpanCases::WrongBox", "0600035A", "IL_000B", "0A000984"),
    Site("CharSpanCases::WrongBox", "0600035A", "IL_001C", "0A000986"),
)
CALLS = {site.dispatch("28", site.raw): site for site in SITES}
EXPECTED = {site: 5 for site in SITES}


def compare(left, right, prior, current):
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            member = MEMBERS[pending.raw]
            require(old == pending.dispatch("10095", member.handler), f"wrong prior Char handler at {line}")
            if member.argument == "Object":
                require(new == old, f"boxed overload changed at {line}")
            else:
                require(new == pending.dispatch("20000", member.token, "System.Char::" + member.name),
                        f"wrong Char dispatch at {line}")
                require(next(current, None) == pending.frame(), f"wrong managed Char leaf at {line}")
            counts[pending] += 1
            pending = None
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            require(list(prior_root(prior, signed.IMAGE)) == list(prior_root(current, signed.IMAGE)),
                    f"prior managed tree changed at {line}")
    require(not pending and counts == EXPECTED, "missing or duplicate Char call")
    require(next(prior, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def inventory(folder):
    require(digest(folder / "audit.tsv") == product.AUDIT and
            digest(folder / "managed.tsv") == product.MANAGED, "wrong batch-fourteen captures")
    counts = Counter()
    handlers = {member.handler.encode() for member in MEMBERS.values()}
    with (folder / "audit.tsv").open("rb") as stream:
        for line in stream:
            site = CALLS.get(line)
            if site:
                require(next(stream, None) == site.dispatch("10095", MEMBERS[site.raw].handler),
                        "wrong baseline handler")
                counts[site] += 1
            elif b"\t10095\t" in line:
                require(line.split(b"\t")[3] not in handlers, "unclassified Char comparison")
    require(counts == EXPECTED, "wrong baseline Char coverage")
    for site in SITES:
        member = MEMBERS[site.raw]
        print(site.entry, site.caller, site.offset, site.raw, member.name, member.argument,
              member.token, "CharInstance/" + member.handler, counts[site], sep="\t")


def managed_lines(stream, expected):
    # Character already has managed String.get_Chars subtrees. Preserve every
    # byte except the new leaf enter/return pairs, including suspend/resume.
    leaves = {("\t".join((*event.row, event.event)) + "\n").encode()
              for site in SITES if MEMBERS[site.raw].argument == "Char"
              for event in site.frame().events()}
    unchanged = sha256()
    for line in stream:
        if line not in leaves:
            unchanged.update(line)
        yield line.decode("utf8")
    require(unchanged.hexdigest() == expected, "prior managed bytes changed")


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == signed.RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong {program} results in {folder}")
    require(digest(before / "audit.tsv") == AUDIT and digest(before / "managed.tsv") == MANAGED,
            "wrong batch-fifteen baseline")
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old, \
            (after / "managed.tsv").open("rb") as new:
        return compare(left, right, parse_events(csv.reader(old, delimiter="\t")),
                       parse_events(csv.reader(managed_lines(new, MANAGED), delimiter="\t")))


def changes(counts):
    require(counts == EXPECTED, "wrong Char coverage")
    return [site.change(counts[site]) for site in SITES if MEMBERS[site.raw].argument == "Char"]


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-fifteen declarations")
    delta = changes(counts)
    table = list(rows(index))
    tasks = defaultdict(Counter)
    wanted = {member.token: member for member in MEMBERS.values()}
    for row in table:
        row["before"] = row["after"]
        if row["module"] == "System.Private.CoreLib" and row["tokens"] in wanted:
            member = wanted.pop(row["tokens"])
            require(row == member.declaration(), "wrong Char signature or native handler")
            if member.argument == "Char":
                row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(not wanted, "missing Char overload")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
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
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong Char changes")
    manifest = (folder / "outputs.sha256").read_text(encoding="utf8").splitlines()
    require(manifest == [f"{sha}  {name}" for name, sha in OUTPUTS.items()], "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    parser.add_argument("--previous", type=Path)
    for key in keys:
        parser.add_argument("--" + key, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--native", type=Path)
    mode.add_argument("--verify", type=Path)
    args = parser.parse_args()
    values = [getattr(args, k) for k in keys]
    if args.verify or args.native:
        if any(values) or args.previous:
            parser.error("inventory and compact verification are separate modes")
        if args.native:
            inventory(args.native)
        else:
            verify(args.verify)
            print("PASS batch sixteen compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-fifteen declarations")
    if args.previous:
        product.replay(args.input, args.previous, args.before)
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch sixteen Priority, 10 Char leaves, 20 boxed controls, prior calls preserved")


if __name__ == "__main__":
    main()
