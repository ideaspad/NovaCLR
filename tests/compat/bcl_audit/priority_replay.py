"""Shared offline replay for direct Priority scalar calls moved to CoreLib IL.

A batch supplies exact prior declarations, native controls, visits per site
and expected child events per visit. The signed input and old capture hashes
anchor the comparison. Archive verification alone never establishes execution.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from functools import cached_property
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import check_capture, preserved
from priority_product import CORE_SHA, digest, ledger, parse_events, prior_root, require, rows, signed
from priority_widths import priority


INVENTORY = Path("tests/compat/coverage/priority-sites.csv")
SITE_HASH = "ac7bd97c28f51a9a451bcc0b860579723fc031409c405fca745a5c630acfc068"
NATIVE = {"Char": "1005E", "Decimal": "100C7", "MathScalar": "100E5", "NativeInteger": "10057"}
FIELDS = ("NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN")
TABLES = ("by-task.csv", "changes.csv", "declarations.csv")


def physical(row):
    return ("\t".join(row) + "\n").encode()


@dataclass(frozen=True)
class Site:
    key: str
    entry: str
    caller: str
    offset: str
    raw: str

    def dispatch(self, code, operand, owner=None):
        return physical((owner or self.entry, self.offset, code, operand, self.entry, self.caller))


def inventory(declarations):
    """Resolve all physical call sites by signature, including repeated MemberRefs."""
    require(digest(INVENTORY) == SITE_HASH, "wrong Priority site inventory")
    bindings = {}
    for key, row in declarations.items():
        identity = priority.binding(row["assembly_identity"], row["type"], row["name"], row["signature"], "")
        require(identity not in bindings, f"duplicate Priority binding for {key}")
        bindings[identity] = key
    for row in rows(INVENTORY):
        if row["binding"] in bindings:
            require(row["opcode"] == "28" and row["entry"] == row["caller"], "expected direct Priority call")
            yield Site(bindings[row["binding"]], row["entry"], row["method"], row["site"], row["token"])


class Migration:
    """Represent one fixed batch. Children omit the root and use zero-based visit indices."""

    def __init__(self, declarations, controls, visits, children, details=None):
        self.declarations = {key: row.copy() for key, row in declarations.items()}
        self.controls = frozenset(controls)
        self.children = children
        self.details = details
        self.sites = tuple(inventory(declarations))
        self.calls = {s.dispatch("28", s.raw): s for s in self.sites}
        self.expected = {s: visits(s) for s in self.sites}
        self.identities = {(row["module"], row["tokens"]): key for key, row in declarations.items()}
        require(len(self.identities) == len(declarations), "duplicate declaration identity")
        require(len(self.calls) == len(self.sites), "duplicate physical call")
        require(self.controls < declarations.keys(), "invalid control or no migration")
        require({s.key for s in self.sites} == declarations.keys(), "missing physical call site")
        require(all(isinstance(n, int) and n > 0 for n in self.expected.values()), "invalid visit count")
        for key, row in declarations.items():
            require(row["before"] == row["after"] == "NATIVE" and row["module"] == "System.Private.CoreLib"
                    and row["static"] == "IL", f"wrong prior declaration for {key}")

    def routes(self, site):
        row = self.declarations[site.key]
        family, handler = row["handler_ids"].split("/")
        require(family in NATIVE, f"unsupported handler family {family}")
        old = site.dispatch(NATIVE[family], handler)
        target = row["type"] + "::" + row["name"]
        new = old if site.key in self.controls else site.dispatch("20000", row["tokens"], target)
        return old, new

    def events(self, site, visit):
        if site.key not in self.controls:
            row = self.declarations[site.key]
            frame = [site.entry, signed.IMAGE, site.caller, site.offset, site.raw,
                     CORE_SHA, row["tokens"], row["type"] + "::" + row["name"]]
            events = [frame + ["enter"], *self.children(site, visit), frame + ["return"]]
            # A matching byte stream cannot legitimize a malformed expectation
            # supplied by a batch. Validate the predicted tree independently.
            require(all(len(e) == 9 and e[8] in ("enter", "return", "service") for e in events),
                    f"wrong scalar event for {site.key}")
            require(len(list(parse_events(events))) == 1, f"expected a single root for {site.key}")
            yield from map(physical, events)

    def compare(self, left, right, prior, current):
        current = iter(current)
        history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
        counts = Counter()
        pending = None
        for line, (old, new) in enumerate(zip_longest(left, right), 1):
            require(old and new, f"dispatch length changed at {line}")
            if pending:
                site, pending = pending, None
                before, after = self.routes(site)
                require(old == before, f"wrong prior route for {site.key} at {line}")
                require(new == after, f"wrong current route for {site.key} at {line}")
                require(counts[site] < self.expected[site], f"duplicate visit at {line}")
                for event in self.events(site, counts[site]):
                    require(next(current, None) == event, f"wrong {site.key} tree at dispatch {line}")
                counts[site] += 1
                continue
            require(old == new, f"unrelated dispatch changed at {line}")
            pending = self.calls.get(old)
            if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
                for _ in prior_root(history, signed.IMAGE):
                    pass
        require(not pending and counts == self.expected, "missing or duplicate Priority site")
        require(next(history, None) is None and next(current, None) is None, "extra managed roots")
        return counts

    def edges(self, counts):
        """Count nested enter edges by caller MethodDef, IL offset and target MethodDef."""
        require(counts == self.expected, "wrong physical visits")
        return self._expected_edges.copy()

    @cached_property
    def _expected_edges(self):
        # Each declaration's detail callback can inspect the same fixed graph.
        return Counter((e[2], e[3], e[6]) for site, n in self.expected.items() if site.key not in self.controls
                       for visit in range(n) for e in self.children(site, visit) if e[8] == "enter")

    def changes(self, counts):
        require(counts == self.expected, "wrong physical visits")
        result = []
        for key, row in self.declarations.items():
            if key in self.controls:
                continue
            matched = [s for s in self.sites if s.key == key]
            sites = " ".join(f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in matched)
            change = dict(row, after="ORIGINAL", handler_ids="", prior_handler=row["handler_ids"],
                          direct=str(sum(counts[s] for s in matched)), sites=sites)
            if self.details:
                extra = self.details(key, counts)
                require(not change.keys() & extra.keys(), "extra fields replace declaration")
                change.update(extra)
            result.append(change)
        return sorted(result, key=lambda row: (row["type"], row["name"], row["signature"]))

    def classify(self, table, counts):
        delta = self.changes(counts)
        remaining = set(self.declarations)
        tasks = defaultdict(Counter)
        for row in table:
            row["before"] = row["after"]
            identity = row["module"], row["tokens"]
            if identity in self.identities:
                key = self.identities[identity]
                require(key in remaining and row == self.declarations[key], f"duplicate or wrong declaration {key}")
                remaining.remove(key)
                if key not in self.controls:
                    row.update(after="ORIGINAL", handler_ids="")
            require(row["after"] in FIELDS, "unknown declaration classification")
            tasks[row["task"]][row["after"]] += 1
        require(not remaining, f"missing declarations {remaining}")
        tasks["TOTAL"] = sum(tasks.values(), Counter())
        return delta, tasks

    def project(self, index, counts, out):
        """Project an already checked index into a fresh private directory."""
        table = list(rows(index))
        delta, tasks = self.classify(table, counts)
        ledger.write(out / "changes.csv", list(delta[0]), delta)
        ledger.write(out / "declarations.csv", list(table[0]), table)
        ledger.write(out / "by-task.csv", ["task", "declared", *FIELDS],
                     ({"task": task, "declared": c.total(), **{k: c[k] for k in FIELDS}}
                      for task, c in sorted(tasks.items())))
        with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
            for name in TABLES:
                print(digest(out / name), name, sep="  ", file=log)

    def verify(self, folder, outputs):
        require(outputs.keys() == set(TABLES), "wrong expected tables")
        require(list(rows(folder / "changes.csv")) == self.changes(self.expected), "wrong changes")
        manifest = "".join(f"{outputs[name]}  {name}\n" for name in TABLES).encode()
        require((folder / "outputs.sha256").read_bytes() == manifest, "wrong output manifest")
        for name in TABLES:
            path = folder / name
            if name != "declarations.csv" or path.exists():
                require(digest(path) == outputs[name], f"wrong output digest for {name}")

    def replay(self, inputs, before, after, audit, managed):
        for name, sha in signed.INPUTS.items():
            require(digest(inputs / name) == sha, f"wrong Priority input {name}")
        check_capture(before, (audit, managed))
        check_capture(after)
        with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
                (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
            return self.compare(left, right, prior, current)


def run(description, migration, audit, managed, index, outputs):
    parser = argparse.ArgumentParser(description=description)
    keys = ("input", "index", "before", "after", "out")
    for key in (*keys, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify:
        if any(values):
            parser.error("--verify is a separate mode")
        migration.verify(args.verify, outputs)
        print("PASS Priority compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == index, "wrong prior declarations")
    counts = migration.replay(args.input, args.before, args.after, audit, managed)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        require(digest(args.index) == index, "prior declarations changed")
        migration.project(args.index, counts, folder)
        migration.verify(folder, outputs)
        folder.rename(args.out)
    controls = sum(n for site, n in counts.items() if site.key in migration.controls)
    print(f"PASS Priority: {counts.total() - controls} roots, {controls} controls, "
          f"{len(migration.changes(counts))} declarations")
