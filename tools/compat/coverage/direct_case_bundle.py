"""Pack direct-case evidence, then replay trusted archives without old build paths.

The ZIP contains the original C# inputs, small fixture assemblies and command
records, never the framework, C11 hosts, compiler or external indexes. Only
local tools are invoked. Never execute archived command strings.
"""

import argparse
from collections import Counter
import csv
import json
from pathlib import Path, PureWindowsPath
import shutil
import sys
import tempfile
import zipfile

import direct_cases as dc
import merge_direct_cases as union
from assign import digest, require


FORMAT = "direct-cases/1"
SITE = tuple(k for k in union.STATUS if k != "summary_sha256")
STEPS = ("reference", "srm", "plain", "traced")
OUTPUTS = ("Priority.dll", "cases.tsv", "raw.tsv", "framework.tsv",
           *(command + ext for command in STEPS for ext in (".exit.json", ".out", ".err")))


def merge(args, batches, out, focus):
    union.merge(argparse.Namespace(out=out, batch=batches, focus=focus, evidence=args.evidence,
                                   members=args.members, surface=args.surface, family=args.family,
                                   dotnet=getattr(args, "dotnet", None)))


def encoded(value):
    return (json.dumps(value, indent=2, sort_keys=True) + "\n").encode()


def put(archive, name, data):
    archive.writestr(zipfile.ZipInfo(name), data, compress_type=zipfile.ZIP_DEFLATED)


def pack(args, work):
    batches = [(Path(path).resolve(strict=True), pin) for path, pin in args.batch]
    require(all(not args.out.is_relative_to(path) for path, _ in batches), "archive inside original batch")
    merged = work / "union"
    merge(args, batches, merged, args.focus)
    report = union.read_json(merged / "summary.json")
    require(report["candidate_keys"] > 0, "no direct candidate to package")
    union_pin = digest(merged / "summary.json")
    if args.union_sha256:
        require(union_pin == args.union_sha256, "prior union mismatch")
    plan = {"format": FORMAT, "union_sha256": union_pin, "batches": [pin for _, pin in batches],
            "files": report["files_sha256"], "focus": report["focus"]}
    target = work / "direct.zip"
    with zipfile.ZipFile(target, "x") as archive:
        put(archive, "manifest.json", encoded(plan))
        for i, (folder, pin) in enumerate(batches):
            batch = union.read_batch(folder, pin)
            for file in sorted([*batch["files_sha256"], "summary.json"]):
                put(archive, f"batch-{i:04d}/" + file, (folder / file).read_bytes())
        for file in sorted([*report["files_sha256"], "summary.json"]):
            put(archive, "union/" + file, (merged / file).read_bytes())
    # Check the ZIP that will be delivered, including any changes during copy.
    sha = digest(target)
    unpack(target, sha, work / "check")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with target.open("rb") as source, args.out.open("xb") as sink:
        shutil.copyfileobj(source, sink)
    require(digest(args.out) == sha, "archive changed in transit")
    print("archive", args.out, args.out.stat().st_size, "bytes, SHA256", sha)


def unpack(path, pin, root):
    require(digest(path) == pin, "bundle digest")
    root.mkdir()
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        require(len(set(n.casefold() for n in names)) == len(names), "duplicate file")
        for name in names:
            parts = name.split("/")
            require(all(part and not part.endswith((".", " ")) and "\\" not in part and ":" not in part
                        for part in parts), "invalid archive path")
            target = root.joinpath(*parts)
            require(target.resolve().is_relative_to(root), "invalid archive path")
            target.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(name) as source, target.open("xb") as sink:
                shutil.copyfileobj(source, sink)
    plan = union.read_json(root / "manifest.json")
    pins = plan["batches"]
    require(plan["format"] == FORMAT and pins and len(set(pins)) == len(pins), "invalid bundle manifest")
    merged = root / "union"
    sums = dc.file_hashes(merged)
    require(sums.pop("summary.json") == plan["union_sha256"] and sums == plan["files"], "union files")
    report = union.read_json(merged / "summary.json")
    require(set(report["batch_inputs"]) == set(pins) and report["files_sha256"] == sums and
            report["focus"] == plan["focus"] and report["candidate_keys"] > 0, "missing batch or case")
    require({p.name for p in root.iterdir()} ==
            {"manifest.json", "union", *(f"batch-{i:04d}" for i in range(len(pins)))}, "bundle layout")
    batches = [(root / f"batch-{i:04d}", p) for i, p in enumerate(pins)]
    for folder, sha in batches:
        require(union.read_batch(folder, sha)["inputs_sha256"] == report["batch_inputs"][sha], "batch identity")
    return batches, plan


def directions(old, new):
    return {"removed": sorted((old - new).elements()), "added": sorted((new - old).elements())}


def rows(folder, batches, filename, fields):
    lookup = {pin: i for i, (_, pin) in enumerate(batches)}
    with (folder / filename).open(encoding="utf-8", newline="") as stream:
        return Counter((lookup[r["summary_sha256"]], *(r[k] for k in fields)) for r in csv.DictReader(stream))


def state(case, batch):
    files = batch["files_sha256"]
    prefix = case["folder"] + "/priority/"
    missing = [step for step in STEPS if prefix + step + ".exit.json" not in files]
    status = "not-run" if missing else case["status"]
    return {"state": status, "missing_steps": missing, "reason": case.get("reason", "")}


def case_changes(before, after):
    changes = []
    for index, ((left, _), (right, _)) in enumerate(zip(before, after, strict=True)):
        old = union.read_json(left / "summary.json")
        new = union.read_json(right / "summary.json")
        require(len(old["cases"]) == len(new["cases"]), "omitted case")
        for x, y in zip(old["cases"], new["cases"], strict=True):
            require((x["source_sha256"], x["folder"]) == (y["source_sha256"], y["folder"]),
                    "changed source or case order")
            prefix = x["folder"] + "/priority/"
            different = [name for name in OUTPUTS if old["files_sha256"].get(prefix + name)
                         != new["files_sha256"].get(prefix + name)]
            changes.append({"batch": index, "case": x["folder"], "source": PureWindowsPath(x["source"]).name,
                            "before": state(x, old), "after": state(y, new), "changed_outputs": different})
    return changes


def rerun(args, batch, out):
    folder, pin = batch
    record = union.read_batch(folder, pin)
    expected = record["inputs_sha256"]
    images = union.local_images(folder, record, args.dotnet, replay=True)
    require(digest(args.reader) == expected["SRM"], "different SRM reader")
    if not args.compare_hosts:
        require(digest(args.native) == expected["traced"] and digest(args.plain) == expected["plain"],
                "different hosts, request --compare-hosts for a directional comparison")
    # Only a trusted CLI recipe is executed, with locations supplied on the
    # new machine. Keep original argv and command streams under original/.
    sources = [folder / case["folder"] / "priority" / PureWindowsPath(case["source"]).name
               for case in record["cases"]]
    reuse = not args.recompile
    options = argparse.Namespace(**vars(args))
    options.out, options.cases, options.members_sha256 = out, sources, dc.GAP_PIN
    # Reconstruct only the additional implementation names and pins. The
    # direct runner prepends the fixed trio from the same local runtime.
    options.implementation = [(p.name, expected[p.name]) for p in images[len(dc.ASSEMBLIES):]]
    options.oracle_from = folder if reuse else None
    options.oracle_sha256 = pin if reuse else None
    options.reuse_fixtures = [(folder, pin)] if reuse else []
    code = dc.run(options)
    output = out / "summary.json"
    actual = union.read_json(output)
    require(code == int(any(c["status"] == "failed" for c in actual["cases"])), "batch status mismatch")
    current = actual["inputs_sha256"]
    require(current["consumer"] == digest(dc.priority.FIXTURE / "consumer.c") and
            current.keys() == expected.keys(), "changed replay inputs")
    for key, sha in expected.items():
        if key == "consumer" and sha == union.LEGACY_CONSUMER and not images:
            continue  # Never replace the newly recorded consumer pin with the historical one.
        if not (args.compare_hosts and key in ("traced", "plain")):
            require(current[key] == sha, f"changed replay input {key}")
    if images:
        require(union.local_images(out, actual, args.dotnet) == images, "changed replay load order")
    return out, digest(output)


def compare(root, previous, current):
    old, new = root / "original/union", root / "current"
    cases = case_changes(previous, current)
    changes = {}
    for name, fields in (("locations", SITE), ("witnesses", ("source_sha256", *union.WITNESS))):
        prior = rows(old, previous, name + ".csv", fields)
        fresh = rows(new, current, name + ".csv", fields)
        drift = directions(prior, fresh)
        changes[name] = {"fields": ["batch", *fields], **drift}
    with (old / "candidates.csv").open(encoding="utf-8", newline="") as a, \
            (new / "candidates.csv").open(encoding="utf-8", newline="") as b:
        keys = directions(Counter(map(union.member, csv.DictReader(a))),
                          Counter(map(union.member, csv.DictReader(b))))
    has_delta = any(row["added"] or row["removed"] for row in changes.values())
    all_passed = all(c["before"]["state"] == c["after"]["state"] == "passed" for c in cases)
    same = not has_delta and not any(keys.values()) and all(
        c["before"] == c["after"] and not c["changed_outputs"] for c in cases)
    return {"all_passed": all_passed, "same_observations": same, "cases": cases,
            "keys": {"fields": list(union.KEY), **keys}, **changes}


def replay(args, batches, plan):
    current = []
    for i, batch in enumerate(batches):
        current.append(rerun(args, batch, args.out / f"run-{i:04d}"))
    merge(args, current, args.out / "current", plan["focus"])
    report = compare(args.out, batches, current)
    report.update(archive_sha256=args.sha256, original_union=plan["union_sha256"],
                  replay_union=digest(args.out / "current/summary.json"), compare_hosts=args.compare_hosts,
                  replay_batches=[sha for _, sha in current], release_approval=None)
    dc.save_json(args.out / "comparison.json", report)
    print("all passed", report["all_passed"], "same observations", report["same_observations"],
          "added", len(report["keys"]["added"]), "removed", len(report["keys"]["removed"]))
    return 0 if report["all_passed"] and report["same_observations"] else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    cmds = parser.add_subparsers(dest="command", required=True)
    for name in ("pack", "verify", "replay"):
        cmd = cmds.add_parser(name)
        for field in ("surface", "family", "members"):
            cmd.add_argument("--" + field, type=Path, required=True)
        cmd.add_argument("--evidence", type=Path, default=dc.priority.ARCHIVE / "evidence.csv")
        cmd.add_argument("--dotnet", type=Path, default=shutil.which("dotnet"),
                         help="local pinned SDK for image checks and replay")
        if name != "verify":
            cmd.add_argument("--out", type=Path, required=True)
        if name == "pack":
            cmd.add_argument("--batch", action="append", nargs=2, required=True, metavar=("FOLDER", "PIN"))
            cmd.add_argument("--union-sha256", help="optional independent pin of previous merge")
            cmd.add_argument("--focus", action="append", default=[])
        else:
            cmd.add_argument("--archive", type=Path, required=True)
            cmd.add_argument("--sha256", required=True)
        if name == "replay":
            for field in ("native", "plain", "reader"):
                cmd.add_argument("--" + field, type=Path, required=True)
            cmd.add_argument("--compare-hosts", action="store_true", help="compare with a different local host pair")
            cmd.add_argument("--recompile", action="store_true", help="compile archived sources from scratch")
    args = parser.parse_args()
    for key, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, key, value.resolve(strict=key != "out"))
    if args.command != "verify":
        require(not args.out.is_relative_to(dc.priority.ROOT) and
                all(not args.out.is_relative_to(p) for p in (args.members.parent, args.surface, args.family)),
                "choose a fresh external destination")
    with tempfile.TemporaryDirectory() as directory:
        temp = Path(directory).resolve()
        if args.command == "pack":
            return pack(args, temp)
        parent = args.out if args.command == "replay" else temp
        if parent != temp:
            parent.mkdir(parents=True)
        batches, plan = unpack(args.archive, args.sha256, parent / "original")
        merge(args, batches, temp / "verified", plan["focus"])
        require(digest(temp / "verified/summary.json") == plan["union_sha256"], "union drift")
        if args.command == "replay":
            require(args.dotnet, "local .NET 10 required")
            return replay(args, batches, plan)
        print("verified offline", len(batches), "batches", plan["union_sha256"])


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, KeyError, TypeError, ValueError, zipfile.BadZipFile) as exc:
        sys.exit(f"direct-case archive rejected: {exc}")
