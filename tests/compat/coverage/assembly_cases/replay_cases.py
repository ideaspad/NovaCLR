"""Supplement TASK-049 with a separate six-entry C# 14 assembly replay.

Run from the checkout root with Python 3.11+ and the frozen Windows x64 inputs.
python -B tests/compat/coverage/assembly_cases/replay_cases.py --surface SURFACE --family FAMILY
    --members PREFLIGHT/members.csv --hosts NY2 --cache PRIVATE_BUILD --out FRESH
python -B tests/compat/coverage/assembly_cases/replay_cases.py --verify FRESH
python -B tests/compat/coverage/assembly_cases/replay_cases.py --index
Full replay executes the .NET oracle first, then both original hosts on the same image.
--verify rechecks saved traces. --index checks the small checked-in declaration supplement alone.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import shutil
import sys
import tempfile

from fixture import Fixture, FILES, isolate, invoke
import gaps
import validate
import priority
from assign import SDK, PACK_VERSION, digest, require

HOSTS = {
    "priority_plain.exe": "4fac9f231a0af8753b886866209d9f89f59924a49e12eb968864e12e8f5999cd",
    "bcl_audit_host.exe": "ee2bfe11709c80b81cfa0694c85f54a81e974d2758ffea6e669b050daabc8203",
}
REVIEWED = "604a9fb11b5656a9ef6e5ebff2373087246560b8bfc1f674de81554ab6da2dc8"
CANDIDATE = "priority/AssemblyCases.dll"
ARCHIVE = Path(__file__).resolve().parent / "archive"
REPORT = {CANDIDATE, "priority/Oracle.dll", "priority/runtime.json", "inputs.json", "build.json",
          "cases.tsv", "calls.json", "raw.tsv", "managed.tsv", "plain.log", "plain.err",
          "audit.log", "audit.err", "summary.json", "evidence.csv", "sites.csv"}


def host_pair(folder):
    require({name: digest(folder / name) for name in HOSTS} == HOSTS, "unexpected frozen host pair")


def execute(work, hosts):
    for label, host in (("plain", "priority_plain.exe"), ("audit", "bcl_audit_host.exe")):
        argv = [hosts / host, work / CANDIDATE, work / "cases.tsv"]
        if label == "audit":
            argv += [work / "raw.tsv", work / "managed.tsv"]
        result = invoke(argv, work)
        (work / (label + ".log")).write_bytes(result.stdout)
        (work / (label + ".err")).write_bytes(result.stderr)
        require(result.returncode == 0 and not result.stderr,
                f"failed {label} replay {result.returncode}\n{result.stderr.decode('utf8', errors='replace')}")


def manifest(folder):
    return "".join(f"{digest(folder / f)}  {f}\n" for f in sorted(REPORT)).encode("ascii")


def save_inputs(folder, args, pending):
    pins = {"surface": digest(args.surface / "surface.jsonl"),
            "family": digest(args.family / "protected.jsonl"),
            "members": digest(args.members), "historical_index": digest(gaps.ARCHIVE / "evidence.csv"),
            "historical_preflight": digest(gaps.ARCHIVE / "preflight-summary.json"),
            "consumer": digest(Path("tests/compat/priority/consumer.c"))}
    data = {"platform": "windows-x64", "sdk": SDK, "runtime": PACK_VERSION, "hosts": HOSTS,
            "sources": pins, "pending": list(pending.values())}
    (folder / "inputs.json").write_text(json.dumps(data, sort_keys=True, indent=2) + "\n",
                                        encoding="utf8", newline="\n")


def archived(folder=ARCHIVE):
    manifest_path = folder / "contents.sha256"
    require(digest(manifest_path) == REVIEWED, "unknown archived manifest")
    rows = (line.split("  ", 1) for line in manifest_path.read_text(encoding="ascii").splitlines())
    table = {name: value for value, name in rows}
    require(set(table) == REPORT, "unexpected archive scope")
    for name in ("inputs.json", "cases.tsv", "summary.json", "evidence.csv", "sites.csv", "build.json"):
        require(digest(folder / name) == table[name], "archive drift " + name)
    report = json.loads((folder / "summary.json").read_bytes())
    data = json.loads((folder / "inputs.json").read_bytes())
    state = json.loads((folder / "build.json").read_bytes())
    require(report["image"] == table[CANDIDATE] and data["hosts"] == HOSTS, "wrong replay identity")
    require(data["sources"]["historical_index"] == digest(gaps.ARCHIVE / "evidence.csv"),
            "historical evidence drift")
    for path in FILES:
        require(state["inputs"][path.name] == digest(path), f"source drift {path.name}")
    with (folder / "evidence.csv").open(encoding="utf8", newline="") as stream:
        claims = list(csv.DictReader(stream))
    with (folder / "sites.csv").open(encoding="utf8", newline="") as stream:
        sites = list(csv.DictReader(stream))
    require([gaps.key(row) for row in claims] == sorted(gaps.TARGETS), "missing declaration key")
    bindings = priority.bindings(sites)
    for row in claims:
        priority.check_claim(row, bindings)
    counts = Counter()
    for site in sites:
        counts[site["member_ref"]] += int(site["calls"])
    require(len(sites) == report["entry_sites"] and counts == report["calls"], "index totals")
    return report


def verify(folder):
    require(digest(folder / "contents.sha256") == REVIEWED, "unknown contents manifest")
    require((folder / "contents.sha256").read_bytes() == manifest(folder), "changed evidence file")
    report = archived()
    data = json.loads((folder / "inputs.json").read_bytes())
    require(data["hosts"] == HOSTS and data["runtime"] == PACK_VERSION and data["sdk"] == SDK, "wrong inputs")
    pending = {gaps.key(row): row for row in data["pending"]}
    require(tuple(pending) == gaps.TARGETS and all(row["evidence"] == "NO_CASE_INDEX"
            for row in pending.values()), "wrong historical scope")
    state = json.loads((folder / "build.json").read_bytes())
    for artifact in (CANDIDATE, "Oracle.dll", "runtime.json"):
        file = folder / "priority" / Path(artifact).name
        require(state["artifacts"][artifact] == digest(file), "changed fixture")
    for name, value in validate.project(folder, pending).items():
        require((folder / name).read_bytes() == value, "projection mismatch " + name)
    return report


def replay(args):
    out = args.out.resolve()
    require(not out.exists(), "refuse to overwrite an existing output")
    hosts = args.hosts.resolve()
    host_pair(hosts)
    pending = gaps.check(args)
    cache = args.cache.resolve()
    require(cache != out and out not in cache.parents, "output cannot contain the cache")
    isolate(cache / "scratch")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        work = Path(temporary) / "report"
        work.mkdir()
        fixture = Fixture(args.dotnet)
        fixture.reference(cache, work)
        shutil.copyfile(cache / "build.json", work / "build.json")
        save_inputs(work, args, pending)
        execute(work, hosts)
        host_pair(hosts)
        for name, value in validate.project(work, pending).items():
            (work / name).write_bytes(value)
        (work / "contents.sha256").write_bytes(manifest(work))
        report = verify(work)
        work.rename(out)
    return report


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--verify", type=Path)
    cli.add_argument("--index", action="store_true", default=None)
    cli.add_argument("--dotnet", type=Path)
    for name in ("surface", "family", "members", "hosts", "cache", "out"):
        cli.add_argument("--" + name, type=Path)
    args = cli.parse_args()
    if args.verify or args.index:
        if sum(v is not None for v in vars(args).values()) != 1:
            cli.error("use --verify or --index alone")
        report = archived() if args.index else verify(args.verify)
        print("PASS frozen index" if args.index else "PASS frozen offline verification")
    else:
        if not args.dotnet and shutil.which("dotnet"):
            args.dotnet = Path(shutil.which("dotnet"))
        if not all(v for k, v in vars(args).items() if k not in ("verify", "index")):
            cli.error("complete replay requires all input, cache, output and host paths")
        report = replay(args)
        print("PASS .NET and two NovaCLR hosts")
    print(json.dumps(report, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, ValueError, IndexError) as error:
        sys.exit(str(error))
