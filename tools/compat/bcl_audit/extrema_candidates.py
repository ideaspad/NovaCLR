"""Join batch-sixteen native extrema dispatches to the .NET 10.0.14 call graph.

From checkout root, run with --scan SCAN.jsonl --index P16/declarations.csv
--audit P16-capture/audit.tsv. Writes TSV to stdout. Each row is a measured
native call site. Its outgoing IL edges are static, not observed executions.
"""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/coverage"))
from priority import TRACE, binding


CORE = "System.Private.CoreLib"
OWNERS = ("System.Single", "System.Double")
OPERATIONS = ("MinNative", "MaxNative", "MinNumber", "MaxNumber", "ClampNative")
INDEX = "5784d648b66b3368ed6f4343424397cbb27ff9c7f300bbe31de099defa823ddc"
DISPATCH = "40026e634b86f7024503bbff66aa78ca42c29e2d6e254a8d8a6ea3e796d75335"
SITES = "ac7bd97c28f51a9a451bcc0b860579723fc031409c405fca745a5c630acfc068"
SCAN = "a9e110f854334214af53bb7b0d96fb3a9ae4acadec763ee6f0f6297dfa3d193d"


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def check_file(path, expected):
    with path.open("rb") as stream:
        require(hashlib.file_digest(stream, "sha256").hexdigest() == expected, f"input drift: {path}")


def rows(path):
    with path.open(encoding="utf8", newline="") as stream:
        yield from csv.DictReader(stream)


def select(index, sites):
    definitions, candidates = {}, {}
    for row in index:
        if row["module"] != CORE or row["kind"] != "method":
            continue
        token = row["tokens"]
        definitions[token] = row["after"]
        if row["type"] not in OWNERS or row["name"] not in OPERATIONS:
            continue
        require(row["after"] == "NATIVE" and row["static"] == "IL" and row["indexed"] == "1" and
                row["handler_ids"].startswith("MathScalar/"), "unexpected extrema declaration")
        key = binding(row["assembly_identity"], row["type"], row["name"], row["signature"], "")
        require(key not in candidates, "duplicate binding")
        candidates[key] = row
    calls = {}
    for site in sites:
        declaration = candidates.get(site["binding"])
        if declaration:
            key = tuple(site[k] for k in TRACE)
            require(key not in calls and key[2] == "28" and key[3].startswith("0A"), "ambiguous call")
            calls[key] = declaration
    require(len(candidates) == 10 and len({r["tokens"] for r in calls.values()}) == 10, "missing declaration")
    return definitions, calls


def visits(lines, calls):
    pairs = {("\t".join(key) + "\n").encode(): key for key in calls}
    counts = Counter()
    for line in lines:
        key = pairs.get(line)
        if key:
            owner, offset, _, _, entry, caller = key
            tag = calls[key]["handler_ids"].split("/")[1]
            expected = f"{owner}\t{offset}\t100E5\t{tag}\t{entry}\t{caller}\n".encode()
            require(next(lines, None) == expected, f"wrong handler: {key}")
            counts[key] += 1
    require(counts == {key: 5 for key in calls}, "wrong visit count")
    return counts


def graph(scan):
    active, current = False, None
    methods, outgoing = {}, defaultdict(list)
    for line in scan:
        kind, *row = json.loads(line)
        if kind == "module":
            if active:
                break
            active = row[0] == CORE
        elif active and kind == "method":
            current = row[3]
            require(current not in methods, "duplicate method")
            methods[current] = row
        elif active and kind == "edge":
            outgoing[current].append(row)
    return methods, outgoing


def describe(declaration, definitions, methods, outgoing):
    token = declaration["tokens"]
    method = methods[token]
    require(method[:3] == [declaration[field] for field in ("type", "name", "signature")] and
            method[4] == "IL" and method[7] and method[8], "wrong static IL declaration")
    edges = []
    for offset, opcode, raw, instantiation, target in outgoing[token]:
        require(opcode == "call" and target in methods, "unreviewed edge")
        owner, name = methods[target][:2]
        status = definitions.get(target, "NOT_INDEXED")
        suffix = f"<{instantiation}>" if instantiation else ""
        edges.append(f"IL_{offset:04X}/{raw}->{target}/{owner}::{name}{suffix}/{status}")
    return method[7], int(method[6]), " ".join(edges)


def run(scan, index, audit):
    sites = Path("tests/compat/coverage/priority-sites.csv")
    for path, sha in ((index, INDEX), (sites, SITES), (scan, SCAN), (audit, DISPATCH)):
        check_file(path, sha)
    definitions, calls = select(rows(index), rows(sites))
    with audit.open("rb") as stream:
        counts = visits(stream, calls)
    with scan.open(encoding="utf8") as stream:
        methods, edges = graph(stream)
    results = []
    for key, declaration in calls.items():
        details = describe(declaration, definitions, methods, edges)
        fields = ("task", "type", "name", "signature", "tokens", "handler_ids")
        results.append([*(declaration[k] for k in fields), *key, counts[key], *details])
    require(len(results) == 10 and counts.total() == 50, "batch-sixteen extrema totals")
    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(["task", "type", "name", "signature", "method_def", "handler", *TRACE,
                     "visits", "il_bytes", "intrinsic_attribute", "static_edges"])
    writer.writerows(sorted(results, key=lambda r: (bool(r[-1]), r[1], r[2])))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("scan", "index", "audit"):
        parser.add_argument("--" + arg, type=Path, required=True)
    options = parser.parse_args()
    run(options.scan, options.index, options.audit)
