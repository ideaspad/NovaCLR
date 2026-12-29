"""Replay the .NET 10.0.14 Priority MinNumber/MaxNumber migration (batch 21).

From the checkout root use Python 3.11+ with --input PRIOR --index R20/declarations.csv
--before CAPTURE20 --after CAPTURE21 --out FRESH. PRIOR contains Priority.dll,
cases.tsv and trace.tsv. Both captures require the plain and audit logs, errors,
audit.tsv and managed.tsv. --verify ARCHIVE only verifies the compact tables.
A capture mismatch or a changed declaration exits nonzero before publication.
"""
import argparse
from collections import Counter, defaultdict
import csv
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import CALLS, CORE_SHA, EXPECTED, SITES, check_capture, preserved
from priority_product import digest, ledger, parse_events, prior_root, require, rows, signed


AUDIT = "b55403c87dd2b39834cb5019c2f7abc8c4b78eee7f58675d88281efe30496571"
MANAGED = "6b061cd581385762eabee0f12214db59aaff0980b6dc837a9fe574803767772b"
INDEX = "d5fe5cc457b470b818dd7d6298f08076b840863342f8deba94bc975a4e97169d"
OUTPUTS = {
    "by-task.csv": "322b4ba0cde399d60f86f31034607f165803ba9a81b54ea80358c6eafd8599ab",
    "changes.csv": "cdf8e668b887c71996d574b0358131a80fe34fdd9a49bfb1fa2733e0e482c6a9",
    "declarations.csv": "9f64fd42e09c637a3e476777a088f3de84af6638714b153d8a5887dc43f186ef",
}

NUMBERS = tuple(site for site in SITES if site.name in ("MinNumber", "MaxNumber"))
NAN = {"Double": "0600120D", "Single": "06001D95"}


def number_events(site):
    # In this fixed corpus each call takes the IsNaN path. Equal non-NaN
    # inputs are covered separately, never inferred from these four sites.
    start, end = site.events()
    yield start
    child = NAN[site.scalar]
    prefix = (site.entry, CORE_SHA, site.token, "IL_0005", child, CORE_SHA, child,
              f"System.{site.scalar}::IsNaN")
    for kind in ("enter", "return"):
        yield ("\t".join((*prefix, kind)) + "\n").encode()
    yield end


def compare(left, right, prior, current):
    current = iter(current)
    # Match retained physical rows at each dispatch, including any suspended
    # frames, rather than subtracting a multiset of newly observed events.
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            site, pending = pending, None
            counts[site] += 1
            il = site.dispatch("20000", site.token, site.target)
            if site.name in ("MaxNative", "MinNative"):
                require(old == new == il, f"changed prior managed control at {line}")
                actual = list(prior_root(history, signed.IMAGE))
                expected = [tuple(row.decode().rstrip("\n").split("\t")) for row in site.events()]
                require(actual == expected, f"wrong prior extrema frame at {line}")
            else:
                require(old == site.dispatch("100E5", site.handler), f"wrong prior handler at {line}")
                if site in NUMBERS:
                    require(new == il, f"wrong Number target at {line}")
                    for event in number_events(site):
                        require(next(current, None) == event, f"wrong Number/IsNaN tree at {line}")
                else:
                    require(old == new, f"changed native clamp at {line}")
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and counts == EXPECTED, "missing or duplicated Number or control call")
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


def declarations():
    for site in SITES:
        row = site.declaration()
        if site.name in ("MaxNative", "MinNative"):
            row.update(before="ORIGINAL", after="ORIGINAL", handler_ids="")
        yield row
    # The two nested definitions already ran in earlier batches. Check their
    # full signatures but do not promote them again for each new incoming edge.
    for scalar, token in NAN.items():
        yield dict(signed.DECLARATION, type=f"System.{scalar}", name="IsNaN", tokens=token,
                   signature=f"cc=00 arity=0 required=1 ({scalar})->Boolean",
                   before="ORIGINAL", after="ORIGINAL", handler_ids="")


def changes(counts):
    require(counts == EXPECTED, "wrong Number coverage")
    return [
        dict(site.declaration(), after="ORIGINAL", handler_ids="", prior_handler="MathScalar/" + site.handler,
             direct=str(counts[site]), sites=f"{site.caller}/{site.offset}/{site.raw}/{counts[site]}",
             nested_target=NAN[site.scalar], nested_site="IL_0005", nested_count=str(counts[site]))
        for site in NUMBERS
    ]


def classify(table, counts):
    delta = changes(counts)
    remaining = {row["tokens"]: row for row in declarations()}
    relevant = set(remaining)
    promoted = {row["tokens"] for row in delta}
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in relevant:
            require(row == remaining.pop(token, None), f"duplicate or wrong Number declaration {token}")
            if token in promoted:
                row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(not remaining, "missing Number, IsNaN or control declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch twenty declarations")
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
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong Number changes")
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
        print("PASS batch 21 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch twenty declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    direct = sum(counts[site] for site in NUMBERS)
    print(f"PASS batch 21 Priority: {direct} Number roots, {direct} IsNaN children, "
          f"{counts.total() - direct} controls, {len(NUMBERS)} declarations")


if __name__ == "__main__":
    main()
