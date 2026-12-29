"""Check two independent boundary replays and reject modified method bodies."""
import argparse
from collections import Counter
import csv
from pathlib import Path

from boundary_check import BATCHES, CORE, check, definition_basis, sha, table


def verify(primary, repeated):
    expected = {p.name for p in primary.iterdir()} - {"priority-calls.jsonl"}
    check(len(expected) == 10 and expected == {p.name for p in repeated.iterdir()}, "missing table")
    for path in sorted(repeated.iterdir()):
        check(sha(path) == sha(primary / path.name), path.name)
        print("PASS same bytes", path.name)
    source_hash = sha(primary / "sources.csv")
    batches = [b for b in BATCHES.values() if source_hash == b.sources]
    check(len(batches) == 1, "unreviewed source batch")
    batch = batches[0]
    entries = list(table(primary / "declarations.csv"))
    indices = {r["row"]: r for r in entries}
    count, witness = Counter(), Counter()
    for hit in table(primary / "direct.csv"):
        count[hit["row"]] += int(hit["calls"])
        if hit["marked"] == "1":
            witness[hit["row"]] += int(hit["calls"])
    check(len(indices) == len(entries) == batch.declarations and
          count.keys() == witness.keys() == indices.keys(), "incomplete direct join")
    check(count.total() == batch.direct and witness.total() == batch.witness, "wrong dispatch totals")
    for key, row in indices.items():
        check((count[key], witness[key]) == (int(row["direct"]), int(row["witness"])), "dispatch mismatch")
    print(f"PASS {len(entries)} native dispatch and witness joins")
    core = {r["tokens"]: r for r in entries if r["module"] == CORE}
    signed = {"06000D49": batch.double_to_int64, "06000D4B": batch.single_to_int32}
    expected = set(signed) if batch.folder == "bcl-mixed" else set()
    check(core.keys() & signed.keys() == expected, "wrong signed conversion partition")
    casts = Counter()
    for row in table(primary / "services.csv"):
        if row["target"] == "06008369":
            casts[row["caller"]] += int(row["events"])
    check(casts.total() == int(core["06008369"]["service"]) == batch.bitcasts and
          all(casts[k] == n for k, n in signed.items()), "wrong signed conversion calls")
    isa, add = "060077FE", "06008364"
    with (primary / "metadata.tsv").open(encoding="utf8") as f:
        methods = {(CORE, r[2]): dict(type=core[r[2]]["type"], il=r[8], regions=int(r[9]),
                   signature=core[r[2]]["signature"].replace("cc=08", "cc=00"))
                   for r in csv.reader(f, delimiter="\t") if r[0] == CORE and r[2] in (isa, add)}
    check(definition_basis(core[isa], methods) == "self_call_ret" and
          definition_basis(core[add], methods) == "platform_throw", "positive controls")
    for token, replacement in ((isa, "28F87700062A"), (add, "162C06733F1C00067A2A")):
        original = methods[CORE, token]["il"]
        methods[CORE, token]["il"] = replacement
        check(definition_basis(core[token], methods) == "mechanism_only", "overbroad body test")
        methods[CORE, token]["il"] = original
        methods[CORE, token]["regions"] = 1
        try:
            definition_basis(core[token], methods)
        except ValueError:
            print("PASS reject non-self or conditional shape and unexpected EH", token)
        else:
            raise ValueError("unvalidated exception region")
    check(core["06008369"]["basis"] == "mechanism_only" and core["060006EB"]["basis"] == "mechanism_only"
          and core["060009E2"]["service"] == "0" and core["06000981"]["tier"] == "candidate",
          "API-wide promotion")
    print("PASS separate service, mechanism and candidate classes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("primary", type=Path)
    parser.add_argument("repeated", type=Path)
    args = parser.parse_args()
    verify(args.primary, args.repeated)
