"""Join optional Windows captures to the static member keys without granting a behavior verdict."""
import argparse
from collections import Counter, defaultdict
import csv
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from collect import KEY, KINDS, case_key, digest, read, records, require, write, write_csv  # noqa: E402

PIN = "e2722359d27ff6d74196048e47cac5137e814e41e70b39c6ea62d4590a108620"
MEMBERS = (*KEY, "case_id", "scope", "token", "interface", "execution")
EXTRA = (*KEY, "scope")
EVENTS = ("case_id", "runner", "target", "library", "header", "application", "corpus", "backend",
          "source", "image", "token", "call_site", "raw")
SOURCES = {"original_il", "vm_service", "platform_service", "optimization", "constant", "unknown"}


def rows(path, header):
    with path.open(encoding="utf-8", newline="") as stream:
        reader = csv.DictReader(stream, strict=True)
        require(reader.fieldnames == list(header), f"wrong header: {path}")
        for row in reader:
            require(None not in row and all(row.values()), f"invalid line {reader.line_num}: {path}")
            yield row


def inventory(root, extra):
    require(digest(root / "summary.json") == PIN, "wrong inventory version")
    summary = read(root / "summary.json")
    for name, expected in summary["files"].items():
        require(digest(root / name) == expected, f"changed inventory: {name}")
    members = {}
    for row in rows(root / "members.csv", MEMBERS):
        key = row["case_id"]
        require(key not in members and row["execution"] == "NOT_RUN", "invalid member")
        members[key] = row["scope"]
    require(len(members) == summary["declarations"]["unique"], "incomplete declarations")
    for path in extra:
        for row in rows(path, EXTRA):
            key = case_key(tuple(row[field] for field in KEY))
            require(row["kind"] in KINDS and row["scope"] in {"inherited", "forwarded", "additional"},
                    f"invalid supplement: {key}")
            require(key not in members, f"duplicate member: {key}")
            members[key] = row["scope"]
    return members, summary


def captures(root, paths, identity, members):
    managed = {row["assembly"] + ".dll" for row in records(root / "types.jsonl")
               if row["role"] == "implementation"}
    images = {row["sha256"] for row in rows(root / "images.csv", ("role", "file", "sha256"))
              if row["role"] == "implementation" and row["file"] in managed}
    evidence = defaultdict(set)
    checked = set()
    for path in paths:
        for row in rows(path, EVENTS):
            key = row["case_id"]
            require(key in members, f"not in member inventory: {key}")
            require(all(row[field] == value for field, value in identity.items()),
                    f"foreign runtime or candidate: {key}")
            require(row["source"] in SOURCES and row["backend"] in {"interp", "aot"},
                    f"unrecognized source or backend: {key}")
            require(row["image"] in images and re.fullmatch(r"(04|06)[0-9A-F]{6}", row["token"])
                    and int(row["token"][2:], 16) and row["call_site"] != "-", f"bad location: {key}")
            if row["source"] == "original_il":
                require(row["token"].startswith("06"), f"method token required: {key}")
            raw = row["raw"]
            require(re.fullmatch(r"[0-9a-f]{64}", raw), "invalid trace hash")
            file = path.parent / "blobs" / raw
            if file not in checked:
                require(file.is_file() and file.stat().st_size and digest(file) == raw, f"bad trace: {raw}")
                checked.add(file)
            evidence[key].add((row["backend"], row["source"]))
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--extra", action="append", type=Path, default=[])
    parser.add_argument("--events", action="append", type=Path, default=[])
    parser.add_argument("--install", type=Path)
    parser.add_argument("--application", type=Path)
    args = parser.parse_args()
    if not (bool(args.events) == bool(args.install) == bool(args.application)):
        parser.error("--events, --install and --application must be supplied together")
    require(not args.out.exists(), "choose a new output directory")
    members, summary = inventory(args.inventory, args.extra)
    identity = {"runner": "NovaCLR", "target": "win-x64", "corpus": summary["implementation_sha256"]}
    if args.events:
        identity.update(library=digest(args.install / "lib/novaclr.lib"),
                        header=digest(args.install / "include/novaclr/api.h"),
                        application=digest(args.application))
    facts = captures(args.inventory, args.events, identity, members)
    counts = Counter()

    def result_rows():
        for key, scope in members.items():
            sources = sorted(facts.get(key, ()))
            if not sources:
                state = "NOT_RUN"
            elif any(source == "unknown" for _, source in sources):
                state = "UNKNOWN"
            else:
                state = "REVIEW_REQUIRED"
            counts[state] += 1
            yield (key, scope, state, "|".join(f"{a}/{b}" for a, b in sources))

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        stage = Path(tmp) / "report"
        stage.mkdir()
        write_csv(stage / "gaps.csv", ("case_id", "scope", "state", "reported_sources"), result_rows())
        write(stage / "gaps.json", {
            "inventory": PIN, "identity": identity if args.events else None, "total": len(members),
            "extra": [digest(path) for path in args.extra], "events": [digest(path) for path in args.events],
            "states": counts, "gaps_sha256": digest(stage / "gaps.csv"),
        })
        stage.rename(args.out)
    print(f"Members {len(members)}, states {dict(counts)}. No behavior verdict.")
    return 3 if counts["NOT_RUN"] or counts["UNKNOWN"] else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, csv.Error) as error:
        sys.exit(f"Gap analysis rejected: {error}")
