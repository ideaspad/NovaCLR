"""Offline union of pinned direct_cases batches. Does not alter any coverage ledger.

Only the SRM-declared member at an executed external IL site is eligible.
A virtual target reached via another type's slot is never a direct reference.
"""

import argparse
from collections import defaultdict
import csv
import json
from pathlib import Path, PureWindowsPath
import re
import shutil
import sys

import direct_cases as direct
from assign import KEY, PACK_VERSION, SDK, digest, require, write_csv
import priority


WITNESS = (*direct.COLUMNS, "case", *direct.SITES, "member_ref", "call_signature", "instantiation")
STATUS = ("summary_sha256", "case", "source_sha256", "caller", "method", "site", "opcode", "token",
          "result", "assembly_identity", "type", "kind", "name", "signature", "member_ref", "call_signature")
EVIDENCE_PIN = "dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a"
# The six-column consumer predates --trace-images. This identity is valid
# only for previously recorded batches without any extra implementation.
LEGACY_CONSUMER = "8a70b953063dc10f729d76db9bb715f3911b85f0e2d695f26ed075865c3f3738"
TOOL_INPUTS = {"members.csv", "SRM", "traced", "plain", "compiler", "oracle", "consumer"}


def read_json(path):
    return json.loads(path.read_bytes())


def member(row):
    return tuple(row[field] for field in KEY)


def managed_index(path):
    require(digest(path) == EVIDENCE_PIN, "fixed evidence digest")
    with path.open(encoding="utf-8", newline="") as stream:
        return {member(row) for row in csv.DictReader(stream) if row["level"] == "MANAGED_CASE"}


def validate_csv(path, columns, rows):
    with path.open(encoding="utf-8", newline="") as stream:
        reader = csv.reader(stream)
        require(tuple(next(reader, ())) == columns and list(reader) == [list(r) for r in rows],
                "reconstructed rows differ from " + path.name)


def extra_images(inputs):
    """DLL names, never paths. The JSON object is sorted, not load-ordered."""
    names = inputs.keys() - TOOL_INPUTS - set(direct.ASSEMBLIES)
    require(all(re.fullmatch(r"[A-Za-z0-9_.-]+\.dll", name) and re.fullmatch(r"[0-9a-f]{64}", inputs[name])
                for name in names), "invalid implementation pin")
    all_names = [*direct.ASSEMBLIES, *names]
    require(len({name.casefold() for name in all_names}) == len(all_names) and
            len({inputs[name] for name in all_names}) == len(all_names), "duplicate implementation")
    return names


def load_names(work, extras, *, failed=False):
    """Check the archived command as data. Only basenames identify images."""
    plain = read_json(work / "plain.argv.json")
    count = len(direct.ASSEMBLIES) + len(extras)
    require(isinstance(plain, list) and len(plain) == 2 * count + 3 and
            all(isinstance(arg, str) and arg for arg in plain) and
            plain[1:-2:2] == ["--load"] * count and tuple(plain[-2:]) == direct.HOST_INPUTS,
            "host argument mismatch")
    names = tuple(PureWindowsPath(p).name for p in plain[2:-2:2])
    require(names[:len(direct.ASSEMBLIES)] == tuple(direct.ASSEMBLIES) and
            set(names[len(direct.ASSEMBLIES):]) == extras, "host load mismatch")
    if not failed or (work / "traced.argv.json").exists():
        traced = read_json(work / "traced.argv.json")
        flags = ["--trace-images"] if extras else []
        require(isinstance(traced, list) and traced[1:] == [*flags, *plain[1:], "raw.tsv"] and
                isinstance(traced[0], str) and traced[0] and plain[0] != traced[0], "host argument mismatch")
    return names


def batch_load_order(folder, cases, extras):
    """All invocations in one batch must use the same recipe."""
    names = None
    for number, row in enumerate(cases):
        require(row["folder"] == f"case-{number:04d}", "batch order")
        work = folder / row["folder"] / "priority"
        failed = row["status"] == "failed"
        if failed and not (work / "plain.argv.json").exists():
            require(not (work / "traced.argv.json").exists(), "missing plain host arguments")
            continue  # A failed compile need not have reached the host.
        current = load_names(work, extras, failed=failed)
        require(names is None or current == names, "inconsistent load order")
        names = current
    require(names is not None, "missing implementation load order")
    return names


def local_images(folder, report, dotnet, *, replay=False):
    """Require local images for replay or offline checks of seven-column traces."""
    inputs = report["inputs_sha256"]
    extras = extra_images(inputs)
    if not extras and not replay:
        return ()
    names = batch_load_order(folder, report["cases"], extras) if extras else direct.ASSEMBLIES
    require(dotnet, "local --dotnet is required to check image traces")
    dotnet = Path(dotnet).resolve(strict=True)
    require(dotnet.is_file() and digest(dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll") ==
            inputs["compiler"], "local compiler mismatch")
    # Resolve every file under the local pack, including the three fixed
    # assemblies. No path from the capture is passed to the filesystem.
    verified = direct.additional_images(dotnet, (), [(name, inputs[name]) for name in names])
    return verified if extras else ()


def read_batch(folder, pin):
    path = folder / "summary.json"
    require(digest(path) == pin, "batch pin")
    report = read_json(path)
    require(report["scope"] == "incremental witnesses only" and report["release_approval"] is None
            and report["sdk"] == SDK and report["runtime"] == PACK_VERSION and report["cases"],
            "wrong direct-case format")
    require(all(row["folder"] == f"case-{number:04d}" for number, row in enumerate(report["cases"])),
            "batch order")
    files = direct.file_hashes(folder)
    require(files.pop("summary.json") == pin and files == report["files_sha256"], "changed batch files")
    inputs = report["inputs_sha256"]
    extras = extra_images(inputs)
    consumer = inputs["consumer"]
    if consumer == LEGACY_CONSUMER:
        require(not extras and all("framework_events" not in row for row in report["cases"]),
                "batch consumer mismatch")
    else:
        require(consumer == digest(priority.FIXTURE / "consumer.c"), "batch consumer mismatch")
    require(inputs["members.csv"] == direct.GAP_PIN and inputs["plain"] != inputs["traced"] and
            inputs["oracle"] == files["Program.cs"] == digest(priority.FIXTURE / "oracle/Program.cs") and
            all(inputs[name] == sha for name, sha in direct.PINNED["win-x64"].items()), "batch inputs")
    return report


def check_clients(work, row, implementations=()):
    for command in ("reference", "srm", "plain", "traced"):
        require(read_json(work / (command + ".exit.json")) == 0, "failed client " + command)
    expected = tuple(p.name for p in implementations) or tuple(direct.ASSEMBLIES)
    require(load_names(work, set(expected[len(direct.ASSEMBLIES):])) == expected, "changed load order")
    for name in ("plain", "traced"):
        require(not (work / (name + ".err")).read_bytes(), "unexpected client diagnostic")
    log = (work / "plain.out").read_bytes()
    require(log == (work / "traced.out").read_bytes(), "inconsistent host output")
    with (work / "cases.tsv").open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.reader(stream, delimiter="\t"))
    require(all(len(r) == 2 + priority.SAMPLES and all(-2**31 <= int(v) < 2**31 for v in r[2:])
                for r in rows), "bad reference table")
    entries = [r[0] + "::" + r[1] for r in rows]
    require((work / "reference.out").read_text(encoding="utf-8").splitlines() ==
            [f"{PACK_VERSION} {len(entries)}"], "reference count")
    require(row["entries"] == entries and row["rows"] == len(rows) * priority.SAMPLES and
            priority.check_pass(log.decode()) == sorted(entries) and
            log.decode().splitlines()[:-1] == [f"PASS {name} {priority.SAMPLES}" for name in entries],
            "reference/host entries")
    return entries


def resolve(call, indexes):
    keys = []
    for index in indexes.values():
        try:
            keys.append(priority.resolve(call, index))
        except ValueError:
            continue
    require(len(keys) <= 1, "ambiguous declaration")
    return keys[0] if keys else None


def locate(calls, selected, indexes, gaps, managed, passed):
    # Do not map a slot to a guessed receiver or consult an implementation token.
    hits = {(site["method"], site["site"]) for site in selected}
    for call in calls:
        if call.get("entry") or call.get("local"):
            continue
        key = resolve(call, indexes)
        if not passed:
            state = "failed-file"
        elif (call["method"], call["site"]) not in hits:
            state = "not-observed"
        elif key in managed:
            state = "already-indexed"
        elif key in gaps:
            state = "candidate"
        else:
            state = "unresolved"
        yield key, state, call


def focus_rows(types, gaps, sites):
    """Flag close signatures as hints only, without promoting them to claims."""
    states = defaultdict(set)
    owners = defaultdict(set)
    for key, state, call in sites:
        if key is None:
            continue
        states[key].add(state)
        if call["op"] == "6F" and state in ("candidate", "already-indexed"):
            owners[key[0], *key[2:]].add(key[1])
    for key, gap in sorted(gaps.items()):
        if key[1] not in types:
            continue
        other = owners[key[0], *key[2:]] - {key[1]}
        reason = next((s for s in ("candidate", "not-observed", "failed-file") if s in states[key]),
                      "no-direct-reference")
        yield [*(gap[k] for k in direct.COLUMNS), reason, "|".join(sorted(other))]


def replay_case(folder, row, gaps, indexes, managed, implementations=()):
    case = folder / row["folder"]
    work = case / "priority"
    require(row["status"] in ("failed", "passed"), "case status")
    passed = row["status"] == "passed"
    calls = []
    if passed or ((work / "srm.exit.json").exists() and read_json(work / "srm.exit.json") == 0):
        with (work / "srm.out").open(encoding="utf-8-sig") as stream:
            calls = [r for r in map(json.loads, stream) if r["suite"] == "priority"]
    selected, claims = [], []
    if passed:
        require(digest(work / PureWindowsPath(row["source"]).name) == row["source_sha256"] and
                digest(work / "Oracle.dll") == digest(folder / "Oracle.dll"), "source or oracle")
        entries = check_clients(work, row, implementations)
        if implementations:
            points, nested = direct.image_rows(work / "raw.tsv", digest(work / "Priority.dll"),
                                               implementations, entries, replay=True)
            require(type(row.get("framework_events")) is int and row["framework_events"] == nested,
                    "framework event count")
        else:
            require(not (work / "framework.tsv").exists() and row.get("framework_events", 0) == 0,
                    "unexpected legacy framework events")
            points = direct.trace_rows(work / "raw.tsv")
        selected, stamps = priority.join(calls, points, entries)
        validate_csv(case / "sites.csv", direct.SITES, stamps)
        require(read_json(case / "observed.json") == selected and len(selected) == row["observed_sites"],
                "observed declarations")
        claims = direct.candidates(selected, stamps, gaps, indexes)
        require(len(claims) == row["candidate_witnesses"], "case witness count")
    sites = list(locate(calls, selected, indexes, gaps, managed, passed))
    require({member(c) for c in claims} == {key for key, state, _ in sites if state == "candidate"},
            "claim/site disagreement")
    return claims, sites


def merge(args):
    gaps = direct.missing(args.members, direct.GAP_PIN)
    managed = managed_index(args.evidence)
    require(managed.isdisjoint(gaps), "managed index overlaps missing list")
    indexes = direct.declarations(args.surface, args.family)
    inputs, witnesses, failed, locations, sites = {}, [], [], [], []
    for path, pin in args.batch:
        folder = Path(path).resolve(strict=True)
        require(pin not in inputs and not args.out.is_relative_to(folder), "duplicate or nested batch")
        report = read_batch(folder, pin)
        implementations = local_images(folder, report, getattr(args, "dotnet", None))
        inputs[pin] = report["inputs_sha256"]
        records = []
        for row in report["cases"]:
            claims, found = replay_case(folder, row, gaps, indexes, managed, implementations)
            if row["status"] == "failed":
                failed.append([pin, row["folder"], row["source"], row["reason"]])
            for claim in claims:
                record = {**claim, "case": row["folder"]}
                records.append(record)
                witnesses.append([pin, row["source_sha256"], *(record[k] for k in WITNESS)])
            sites.extend(found)
            for key, state, call in found:
                declaration = key or (call["identity"], call["type"], "", "", "")
                locations.append([pin, row["folder"], row["source_sha256"], call["caller"], call["method"],
                                  call["site"], call["op"], call["token"], state, *declaration,
                                  call["name"], call["signature"]])
        keys = sorted({member(row) for row in records})
        require(len(records) == report["candidate_witnesses"] and len(keys) == report["candidate_keys"],
                "batch totals")
        validate_csv(folder / "witnesses.csv", WITNESS, ([row[k] for k in WITNESS] for row in records))
        validate_csv(folder / "candidates.csv", direct.COLUMNS,
                     ([gaps[key][k] for k in direct.COLUMNS] for key in keys))
    require(not args.out.is_relative_to(priority.ROOT) and
            all(not args.out.is_relative_to(p) for p in (args.members.parent, args.surface, args.family)),
            "choose an external output directory")
    union = sorted({key for key, state, _ in sites if state == "candidate"})
    args.out.mkdir(parents=True)
    write_csv(args.out / "candidates.csv", direct.COLUMNS, ([gaps[key][k] for k in direct.COLUMNS] for key in union))
    write_csv(args.out / "witnesses.csv", ("summary_sha256", "source_sha256", *WITNESS), witnesses)
    write_csv(args.out / "locations.csv", STATUS, locations)
    write_csv(args.out / "failed.csv", ("summary_sha256", "case", "source", "reason"), failed)
    write_csv(args.out / "focus.csv", (*direct.COLUMNS, "result", "other_callvirt_owners"),
              focus_rows(set(args.focus), gaps, sites))
    summary = {"scope": "offline incremental union only", "release_approval": None,
               "batch_inputs": inputs, "fixed_managed_index": EVIDENCE_PIN, "focus": sorted(set(args.focus)),
               "candidate_keys": len(union), "witnesses": len(witnesses), "failed_files": len(failed),
               "files_sha256": direct.file_hashes(args.out)}
    direct.save_json(args.out / "summary.json", summary)
    print("offline union", len(inputs), "batches", len(union), "keys", len(witnesses),
          "witnesses", len(failed), "failed files", digest(args.out / "summary.json"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--batch", action="append", nargs=2, required=True, metavar=("FOLDER", "PIN"))
    parser.add_argument("--focus", action="append", default=[], help="report missing keys on this exact type")
    parser.add_argument("--evidence", type=Path, default=priority.ARCHIVE / "evidence.csv")
    parser.add_argument("--dotnet", type=Path, default=shutil.which("dotnet"),
                        help="local pinned SDK for offline image checks")
    for name in ("surface", "family", "members", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    for key, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, key, value.resolve(strict=key != "out"))
    merge(args)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, TypeError) as exc:
        sys.exit(f"direct-case union rejected: {exc}")
