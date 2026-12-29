"""Replay Priority batch twenty offline with Python 3.11+ from the checkout root.

Use --input PRIOR --index J1/declarations.csv --before J1-capture
--after R20-capture --out FRESH. Each capture needs both plain/audit logs,
empty errors, audit.tsv and managed.tsv. --verify DIR checks the compact
tables and their manifest only. It does not replay captures or run hosts.
"""
import argparse
from collections import Counter, defaultdict
import csv
from hashlib import sha256
from itertools import zip_longest
from pathlib import Path
import tempfile

import priority_rotate as rotate
from priority_product import CORE_SHA, LinkedFrame, digest, ledger, parse_events, prior_root, require, rows, signed


AUDIT = "1fc8b8f33a351df111a66d7b24c3bd98441eb2c9a7f0a072807186fc7076a9b7"
MANAGED = "6717f245a24767b0f109f107d2ea80e3d8b2adc978c2bbf56fe4f21dce1897f4"
INDEX = "c996f823ea4d2c9ad0f29c972cab287a2245a3084af6c79fbc946f337971c148"
# Derived from the pinned batch-nineteen ledger before capture replay.
# A matching projection does not by itself establish any execution path.
OUTPUTS = {
    "by-task.csv": "02c0cc1a2acf0fb2bbb5af5a457c736ad64ff7307afe22e586fb423f9d92c518",
    "changes.csv": "0a26908ec08ace192186c083897d9f6f3ad6b269565f54eece22f554a2767d04",
    "declarations.csv": "d5fe5cc457b470b818dd7d6298f08076b840863342f8deba94bc975a4e97169d",
}

# Batch seventeen pinned caller, offset, MemberRef and native handler for
# all thirty rotation sites. Only these four direct MemberRefs now change.
# On x64 the UIntPtr bodies call the corresponding UInt64 body at IL_0003.
TARGETS = {
    "0A002D83": ("UInt64", "RotateLeft", "06002D07", ""),
    "0A002D84": ("UInt64", "RotateRight", "06002D0A", ""),
    "0A002D8C": ("UIntPtr", "RotateLeft", "06002D08", "06002D07"),
    "0A002D8D": ("UIntPtr", "RotateRight", "06002D0B", "06002D0A"),
}


def frame(site):
    _, direction, token, child = TARGETS[site.raw]
    name = rotate.BITS + "::" + direction
    root = (site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, token, name)
    if not child:
        return LinkedFrame(root, "return", ())
    leaf = (site.entry, CORE_SHA, token, "IL_0003", child, CORE_SHA, child, name)
    return LinkedFrame(root, "return", (LinkedFrame(leaf, "return", ()),))


def compare(left, right, prior, current):
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            site = pending
            pending = None
            if site.token:
                # These fourteen wrappers moved in batch seventeen. Some are
                # already calling the same UInt64 helpers as today's new roots.
                tree = site.frame()
                require(old == new == site.dispatch("20000", site.token, tree.row[7]),
                        f"wrapper dispatch changed at {line}")
                require(next(prior, None) == next(current, None) == tree, f"wrong wrapper tree at {line}")
            else:
                require(old == site.dispatch(site.opcode, site.handler), f"wrong prior handler at {line}")
                if site.raw in TARGETS:
                    tree = frame(site)
                    require(new == site.dispatch("20000", tree.row[6], tree.row[7]),
                            f"wrong BitOperations dispatch at {line}")
                    require(next(current, None) == tree, f"wrong BitOperations tree at {line}")
                else:
                    require(old == new, f"native control changed at {line}")
            counts[site.raw] += 1
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = rotate.CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            require(list(prior_root(prior, signed.IMAGE)) == list(prior_root(current, signed.IMAGE)),
                    f"prior managed tree changed at {line}")
    require(not pending and counts == rotate.EXPECTED, "missing or duplicated rotation or control")
    require(next(prior, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def managed_lines(stream, expected):
    # Preserve every previous byte, even historical calls to the same helper.
    # Require the exact new wire format too, not just equivalent CSV fields.
    additions = Counter()
    for raw in TARGETS:
        for event in frame(rotate.SITES[raw]).events():
            additions[("\t".join((*event.row, event.event)) + "\n").encode()] += rotate.EXPECTED[raw]
    unchanged = sha256()
    for line in stream:
        if line in additions:
            additions[line] -= 1
        else:
            unchanged.update(line)
        yield line.decode("utf8")
    require(not any(additions.values()), "missing or duplicate managed events")
    require(unchanged.hexdigest() == expected, "prior managed bytes changed")


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == signed.RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong {program} results in {folder}")
    require(digest(before / "audit.tsv") == AUDIT and digest(before / "managed.tsv") == MANAGED,
            "wrong batch-nineteen capture")
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old, \
            (after / "managed.tsv").open("rb") as new:
        return compare(left, right, parse_events(csv.reader(old, delimiter="\t")),
                       parse_events(csv.reader(managed_lines(new, MANAGED), delimiter="\t")))


def changes(counts):
    require(counts == rotate.EXPECTED, "unverified rotation coverage")
    delta = []
    for raw, (scalar, method, token, _) in TARGETS.items():
        site = rotate.SITES[raw]
        old = rotate.declaration(rotate.BITS, scalar, method, token, site.handler)
        # Count the old wrapper children separately. A new invocation of an
        # existing helper is not a new declaration or a new IL-covered method.
        prior = [s for s in rotate.ROOTS if s.child == token]
        nested = [(r, t) for r, (_, _, t, child) in TARGETS.items() if child == token]
        old_state = "NATIVE+ORIGINAL" if prior else "NATIVE"
        delta.append(dict(old, before=old_state, after="ORIGINAL", prior_handler=old["handler_ids"],
                          handler_ids="", direct=str(counts[raw]), sites=site.evidence(counts[raw]),
                          nested=str(sum(counts[r] for r, _ in nested)),
                          nested_sites=" ".join(f"{t}/IL_0003/{token}/{counts[r]}" for r, t in nested),
                          prior_nested=str(sum(counts[s.raw] for s in prior)),
                          prior_nested_sites=" ".join(sorted(
                              f"{s.token}/IL_0002/{token}/{counts[s.raw]}" for s in prior))))
    return sorted(delta, key=lambda row: row["tokens"])


def classify(table, counts):
    delta = changes(counts)
    wanted = {item["tokens"]: item for item in delta}
    seen = set()
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in wanted:
            require(token not in seen, f"duplicate rotation declaration {token}")
            seen.add(token)
            item = wanted[token]
            prior = {field: item[field] for field in signed.DECLARATION}
            prior.update(after=item["before"], handler_ids=item["prior_handler"])
            require(row == prior, f"wrong BitOperations signature, state or handler {token}")
            row.update(after=item["after"], handler_ids=item["handler_ids"])
        tasks[row["task"]][row["after"]] += 1
    require(len(seen) == len(delta) == 4, "missing BitOperations declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-nineteen declarations")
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
    require(list(rows(folder / "changes.csv")) == changes(rotate.EXPECTED), "wrong BitOperations changes")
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
    parser.add_argument("--verify", type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify:
        if any(values):
            parser.error("compact verification is a separate mode")
        verify(args.verify)
        print("PASS batch twenty compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-nineteen declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch twenty Priority, 20 roots, 10 new nested calls, 4 changed declarations")


if __name__ == "__main__":
    main()
