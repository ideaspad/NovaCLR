"""Check TASK-049 external declaration keys against the frozen preflight before a replay."""
import argparse
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/coverage"))
from assign import KEY, check_input, digest, require
from evidence import family_input

ARCHIVE = Path("tests/compat/coverage")
PARTITION = Path("tests/compat/priority/all_literals/partition32.json")
RUNTIME = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
ASSEMBLY = "System.Reflection.Assembly"
NAME = ASSEMBLY + "Name"
PROPERTIES = "cc=28 arity=0 required=0 ()->"
STREAM = "cc=20 arity=0 required=1 (String)->class [System.Runtime]System.IO.Stream"
TARGETS = (
    (RUNTIME, ASSEMBLY, "method", "GetManifestResourceStream", STREAM),
    (RUNTIME, ASSEMBLY, "property", "Location", PROPERTIES + "String"),
    (RUNTIME, NAME, "property", "CultureName", PROPERTIES + "String"),
    (RUNTIME, NAME, "property", "Version", PROPERTIES + "class [System.Runtime]System.Version"),
)


def key(row):
    return tuple(row[k] for k in KEY)


def select(row):
    if row["kind"] == "property":
        return "get_" + row["name"], row["signature"].replace("cc=28 ", "cc=20 ", 1)
    return row["name"], row["signature"]


def inputs(parser):
    for field in ("surface", "family", "members"):
        parser.add_argument("--" + field, type=Path, required=True)


def check(args):
    check_input(args.surface)
    family_input(args.family)
    expect = "c970f28c1eaa3a7318e2d770ab0151fae70edda6162413e1a180f6cdc7de2ef5"
    require(digest(PARTITION) == expect, "unknown literal partition")
    partition = json.loads(PARTITION.read_bytes())
    summary = ARCHIVE / "preflight-summary.json"
    require(digest(summary) == partition["worklist_sha256"], "changed preflight")
    base = json.loads(summary.read_bytes())
    require(digest(args.members) == base["missing_members_sha256"], "unknown preflight members")
    require(digest(ARCHIVE / "evidence.csv") == base["evidence_sha256"], "changed evidence")
    pending = {}
    with args.members.open(encoding="utf8", newline="") as stream:
        for row in csv.DictReader(stream):
            item = key(row)
            if item in TARGETS:
                require(row["task"] == "TASK-036" and row["scope"] == "public"
                        and row["evidence"] == "NO_CASE_INDEX" and item not in pending,
                        "mistaken claim of a missing public declaration")
                pending[item] = row
    require(set(pending) == set(TARGETS), "case gap missing")
    with (ARCHIVE / "evidence.csv").open(encoding="utf8", newline="") as stream:
        require(not any(key(row) in pending for row in csv.DictReader(stream)), "already covered")
    images = {}
    methods = {}
    declarations = {}
    with (args.surface / "surface.jsonl").open(encoding="utf8") as stream:
        for row in map(json.loads, stream):
            if row["kind"] == "assembly":
                images[row["assembly"]] = row["identity"]
            if row.get("type") not in (ASSEMBLY, NAME) or images.get(row["assembly"]) != RUNTIME:
                continue
            if row["kind"] in ("method", "accessor"):
                methods[row["token"]] = row
            if row["kind"] in ("method", "property"):
                declaration = (RUNTIME, *(row[k] for k in KEY[1:]))
                if declaration in pending:
                    require(declaration not in declarations, "duplicate declaration")
                    declarations[declaration] = row
    index = {}
    for declaration in TARGETS:
        row = declarations[declaration]
        member, signature = select(row)
        tokens = row.get("methods", [row["token"]])
        hits = [token for token in tokens if (methods[token]["type"], methods[token]["name"],
                methods[token]["signature"]) == (row["type"], member, signature)]
        require(len(hits) == 1, "missing exact reference method")
        index[declaration] = dict(pending[declaration], member_ref=member, call_signature=signature,
                                  reference_declaration=row["token"], reference_method=hits[0])
    return index


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    inputs(parser)
    for item in check(parser.parse_args()).values():
        print(json.dumps(item, ensure_ascii=False, sort_keys=True))
