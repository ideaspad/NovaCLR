"""Diagnose unmapped declarations. A matching ancestor does not prove virtual dispatch."""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
from paths import Graph, TYPE, require
from frozen import snapshot
from report import INPUTS


def inspect(folder, bases, ledger):
    summary = snapshot(ledger)
    for path, expected in ((folder / "scan.jsonl", INPUTS["scan.jsonl"]),
                           (bases, "0d603a741e868744f90b26b6817ec481c90786a82f606f0c890663d340491183"),
                           (ledger, summary["hashes"]["ledger.csv"])):
        with path.open("rb") as stream:
            require(hashlib.file_digest(stream, "sha256").hexdigest() == expected, "audit input drift")
    graph = Graph(folder / "scan.jsonl")
    parents = {}
    with bases.open(encoding="utf-8") as stream:
        for line in stream:
            module, name, parent = json.loads(line)
            require((module, name) not in parents, "duplicate parent record")
            parents[module, name] = parent
    counts = Counter()
    with ledger.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["static"] != "unresolved":
                continue
            current = row["module"], row["type"]
            seen = set()
            matches = []
            while current in parents:
                require(current not in seen, "cyclic parent chain")
                seen.add(current)
                match = TYPE.fullmatch(parents[current])
                if not match:
                    break
                current = graph.resolve(match[1], match[2]), match[2]
                matches = graph.find(*current, row["kind"], row["name"], row["signature"])
                if matches:
                    break
            result = "candidate" if matches else "unknown"
            counts[result] += 1
            print(result, row["task"], row["module"], row["type"], row["kind"], row["name"],
                  row["signature"], "->", current[1] if matches else "?",
                  " ".join(m + ":" + t for m, t in matches))
    print("Ancestor candidates only", dict(counts))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("bases", type=Path)
    parser.add_argument("ledger", type=Path)
    args = parser.parse_args()
    inspect(args.capture, args.bases, args.ledger)
