"""Replay the deterministic receiver sample. No compiler or runtime is executed."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import cases
import extras
import receivers
from clients import digest, require
from combine import load
from recheck import read


def records(path):
    with path.open(newline="", encoding="utf-8") as stream:
        return list(csv.DictReader(stream))


def check(folder, config):
    identity, selected, stats = load(folder)
    require(identity["config"] == config and identity["declarations"] == 54602, "wrong profile")
    require(len(selected) == len(receivers.ENTRIES) == 82, "receiver denominator changed")
    groups = read(folder / "oracle/signatures.json")
    members = {}
    for group in groups:
        m = group["member"]
        key = tuple(m[x] for x in ("assembly_identity", "type", "kind", "name", "signature"))
        case_id = hashlib.sha256(json.dumps(key, separators=(",", ":")).encode()).hexdigest()
        require(case_id == m["case_id"] and m["scope"] == "public" and key in receivers.ENTRIES and
                members.setdefault(case_id, m) == m, "changed signature or member identity")
    expected = cases.groups(members.values(), extras, receivers.select)
    observed = (json.loads(line) for line in (folder / "oracle/calls.jsonl").read_text(encoding="utf-8").splitlines())
    for plan, group, wrapper in zip(expected, groups, observed, strict=True):
        require(all(group[k] == v for k, v in plan.items()) and group["wrapper"] == wrapper and
                len(group["sites"]) == 1, "wrapper or observation plan changed")
        site = group["sites"][0]
        calls = [c for c in wrapper["calls"] if all(site[k] == v for k, v in c.items())]
        require(len(calls) == 1 and site["assembly"] == "System.Private.CoreLib" and
                site["owner"] == group["member"]["type"] and site["boundary"] == "IL" and
                site["bytes"] > 0, "no unique physical IL target")
    rows = records(folder / "behavior.csv")
    runs = read(folder / "Surface/runs.json")
    require(len(rows) == len(selected) and {row["case_id"] for row in rows} == selected, "changed behavior keys")
    for row in rows:
        batch = [r for r in runs if r["case_id"] == row["case_id"]]
        require(len(batch) == int(row["calls"]) and
                sum(r["direct_il"] for r in batch) == int(row["direct_il"]) and
                sum(r["status"] == "MATCH" for r in batch) == int(row["match"]) and
                sum(r["status"] == "REJECTED" for r in batch) == int(row["rejected"]), "behavior drift")
    print(config, "declarations", len(selected), "all inputs entered and matched", stats["direct_all_match"])
    return selected, runs


def pack(dest, folders):
    dest.mkdir(parents=True)
    for file in ("values_replay.py", "cases.py", "extras.py", "numeric.py", "receivers.py",
                 "clients.py", "combine.py", "compare.py", "recheck.py"):
        shutil.copyfile(HERE / file, dest / file)
    for folder, name in folders:
        # Keep the generated wrapper and the unchanged raw observations.
        # Do not copy framework binaries, the SDK, or the native clients.
        for pattern in ("summary.json", "scripts.json", "behavior.csv", "rejections.json",
                        "oracle/Surface.dll", "oracle/Surface.cs", "oracle/signatures.json",
                        "oracle/expected.tsv", "oracle/requests.tsv", "oracle/calls.jsonl", "oracle/pins.json",
                        "clients/inputs.json", "clients/Surface.dll", "clients/requests.tsv",
                        "clients/*-host.log", "clients/*-trace.log", "Surface/events.csv",
                        "Surface/runs.json", "Surface/blobs/*"):
            for original in folder.glob(pattern):
                target = dest / name / original.relative_to(folder)
                target.parent.mkdir(exist_ok=True, parents=True)
                shutil.copyfile(original, target)
    pins = {p.relative_to(dest).as_posix(): digest(p) for p in sorted(dest.rglob("*")) if p.is_file()}
    (dest / "files.json").write_text(json.dumps(pins, indent=2) + "\n", encoding="ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", type=Path)
    parser.add_argument("--debug", type=Path)
    parser.add_argument("--previous", type=Path, action="append", default=[])
    parser.add_argument("--portable", type=Path)
    args = parser.parse_args()
    if not args.release and not args.debug:
        pins = read(HERE / "files.json")
        actual = {p.relative_to(HERE).as_posix(): digest(p) for p in HERE.rglob("*")
                  if p.is_file() and p != HERE / "files.json" and "__pycache__" not in p.parts}
        require(pins == actual, "portable inventory or input hash changed")
        args.release, args.debug = HERE / "Release", HERE / "Debug"
    require(args.release and args.debug, "both configurations are required")
    folders = [(args.release, "Release"), (args.debug, "Debug")]
    for file in ("oracle/Surface.dll", "oracle/signatures.json", "oracle/expected.tsv"):
        require(digest(args.release / file) == digest(args.debug / file), "different corpus")
    keys, runs = check(*folders[0])
    require((keys, runs) == check(*folders[1]), "results or failure snapshots differ")
    previous = set()
    for path in args.previous:
        prior = records(path / "behavior.csv")
        ids = {row["case_id"] for row in prior}
        require(len(prior) == len(ids) and not ids.intersection(previous | keys), "overlapping member key")
        previous.update(ids)
    print("Equal configurations. Previous disjoint declaration keys checked", len(previous))
    if args.portable:
        pack(args.portable, folders)


if __name__ == "__main__":
    main()
