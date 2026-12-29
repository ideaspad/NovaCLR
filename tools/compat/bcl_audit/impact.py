"""Reverse a frozen set of direct call edges. Results are potential reachability only."""
import argparse
from collections import defaultdict, deque
import csv
import hashlib
from frozen import snapshot
from pathlib import Path


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        yield from csv.DictReader(stream)


def reverse_paths(edges, targets):
    callers = defaultdict(list)
    for row in edges:
        if row["resolution"] == "direct":
            callers[row["target"]].append((row["module"] + ":" + row["caller"], int(row["il"])))
    queue = deque(sorted(set(targets)))
    via = {target: (0, None, None) for target in queue}
    while queue:
        target = queue.popleft()
        for caller, offset in callers.get(target, ()):
            if caller not in via:
                via[caller] = via[target][0] + 1, target, offset
                queue.append(caller)
    return via


def roots(ledger, via):
    for row in ledger:
        if row["kind"] == "field":
            continue
        keys = (row["module"] + ":" + token for token in row["tokens"].split())
        matches = [(via[k][0], k) for k in keys if k in via]
        if matches:
            yield min(matches), row


def explain(folder, targets, limit):
    summary = snapshot(folder / "ledger.csv")
    for name in ("edges.csv", "ledger.csv", "boundaries.csv"):
        with (folder / name).open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != summary["hashes"][name]:
                raise ValueError("wrong audit table: " + name)
    bounds = {r["module"] + ":" + r["token"]: r for r in rows(folder / "boundaries.csv")}
    if not targets <= bounds.keys():
        raise ValueError("unknown boundary: " + str(sorted(targets - bounds.keys())))
    via = reverse_paths(rows(folder / "edges.csv"), targets)
    hits = sorted(roots(rows(folder / "ledger.csv"), via), key=lambda hit: hit[0])
    if len(targets) == 1 and len(hits) != int(bounds[next(iter(targets))]["direct_static_reach"]):
        raise ValueError("reverse paths disagree with forward reachability")
    for key in sorted(targets):
        r = bounds[key]
        print(key, r["mvid"], r["type"], r["name"], r["signature"], r["body"])
    print(f"Static union: {len(hits)} declarations. Dynamic targets excluded. No runtime failures inferred.")
    for (_, node), row in hits[:limit]:
        print(row["task"], row["assembly_identity"], row["type"], row["kind"], row["name"], row["signature"])
        while via[node][1] is not None:
            _, target, offset = via[node]
            print(f"  {node} IL_{offset:04X} -> {target}")
            node = target
        print("  boundary", node)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("targets", nargs="+", help="Module:MethodDef in boundaries.csv")
    parser.add_argument("--limit", type=int, help="maximum example chains to print, default all")
    args = parser.parse_args()
    explain(args.folder, set(args.targets), args.limit)
