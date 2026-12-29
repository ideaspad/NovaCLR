"""Prepare independent Priority fixtures from existing .cs or .cs.in files.

Use 'plan --cases FILE_OR_DIRECTORY ... --out DIR', then pass the printed
arguments to direct_cases.py. Explicit --implementation DLL SHA256 pairs
are checked in the local .NET pack and included in the same order.
Use 'check --plan DIR PIN --batch DIR PIN' to match the captured targets.
Discovery never executes the fixtures. Use direct_case_bundle.py for evidence.
"""

import argparse
import json
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess
import sys
import tempfile

import direct_cases as dc
import merge_direct_cases as union
from assign import PACK_VERSION, SDK, digest, require, write_csv


HELPER = Path(__file__).with_name("DirectCaseSources.cs")
COLUMNS = ("case", "source", "source_sha256", "fixture", "fixture_sha256", "original", "entry")
FORMAT = "direct-case-plan/1"


def sources(paths):
    """Match the direct runner's one-directory depth. Never expand a template."""
    selected = []
    for path in paths:
        path = path.resolve(strict=True)
        items = sorted(p for p in path.iterdir() if p.name.endswith((".cs", ".cs.in"))) \
            if path.is_dir() else [path]
        require(items, f"no source at {path}")
        for source in items:
            require(source.is_file() and source.name.endswith((".cs", ".cs.in")), f"wrong source {source}")
            base = source.name.removesuffix(".in").removesuffix(".cs")
            require(re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.-]*", base), f"invalid source name {source.name}")
            selected.append((source.resolve(strict=True), base + ".cs"))
    require(selected and len({p for p, _ in selected}) == len(selected) and
            len({name.casefold() for _, name in selected}) == len(selected), "duplicate source or fixture name")
    return selected


def analyze(dotnet, jobs, work):
    """Compile the reader once per plan, using only the installed .NET 10 SDK."""
    tools = dotnet.parent / "sdk" / SDK / "Roslyn/bincore"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PACK_VERSION / "ref/net10.0"
    reader = work / "DirectCaseSources.dll"
    refs = sorted(pack.glob("*.dll"))
    require(refs and dotnet.is_file(), "missing pinned SDK or reference pack")
    for name in ("Microsoft.CodeAnalysis", "Microsoft.CodeAnalysis.CSharp"):
        dest = work / (name + ".dll")
        shutil.copyfile(tools / dest.name, dest)
        refs.append(dest)
    (work / "refs.rsp").write_text("".join(f'-reference:"{p}"\n' for p in refs), encoding="utf-8")
    dc.save_json(work / "DirectCaseSources.runtimeconfig.json", {"runtimeOptions": {
        "tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": PACK_VERSION}}})
    dc.save_json(work / "jobs.json", jobs)
    commands = [
        ("build", tools / "csc.dll", "-nologo", "-noconfig", "-nostdlib+", "-deterministic+",
         "-langversion:14", "-target:exe", "-out:" + reader.name, "@refs.rsp", HELPER),
        ("inspect", "--fx-version", PACK_VERSION, reader, PACK_VERSION, pack, "jobs.json")]
    for step, *args in commands:
        if dc.process(work, step, dotnet, *args):
            details = [(work / (step + ext)).read_text(encoding="utf-8-sig", errors="replace")
                       for ext in (".out", ".err")]
            raise ValueError(step + " failed\n" + "".join(details)[:2400])
    return union.read_json(work / "inspect.out")


def targets(records):
    rows, seen, owners = [], set(), set()
    ordinal = 0
    for item in records:
        entries = item["targets"]
        if not entries:
            continue
        require(entries == sorted(entries, key=lambda t: t["entry"].split("::")), "unexpected target order")
        local = {}
        for target in entries:
            entry = target["entry"]
            spelling = entry.split("::")[0]
            owner = spelling.casefold()
            require(re.fullmatch(dc.priority.ENTRY, entry) and entry.casefold() not in seen and
                    owner not in owners and local.setdefault(owner, spelling) == spelling,
                    f"duplicate or invalid target {entry}")
            seen.add(entry.casefold())
            rows.append([f"case-{ordinal:04d}", item["source"], item["source_sha256"], item["fixture"],
                         item["fixture_sha256"], target["original"], entry])
        owners.update(local)
        ordinal += 1
    require(rows, "no public static int(int) targets")
    return rows


def implementations(dotnet, requested):
    if not requested:
        return []
    fixed = [(name, dc.PINNED["win-x64"][name]) for name in dc.ASSEMBLIES]
    dc.additional_images(dotnet, (), [*fixed, *requested])
    return [arg for name, pin in requested for arg in ("--implementation", name, pin)]


def prepare(args):
    selected = sources(args.cases)
    out = args.out.resolve()
    require(not out.exists() and not out.is_relative_to(dc.priority.ROOT) and
            not any(out.is_relative_to(p.resolve()) for p in args.cases), "choose a fresh external plan")
    require(args.dotnet, "local .NET 10 SDK required")
    dotnet = Path(args.dotnet).resolve(strict=True)
    extra = implementations(dotnet, getattr(args, "implementation", ()))
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        work = Path(tmp)
        root = work / "plan"
        fixtures = root / "cases"
        fixtures.mkdir(parents=True)
        original = [digest(p) for p, _ in selected]
        jobs = [{"source": str(p), "output": str(fixtures / name),
                 "stem": re.sub(r"[^A-Za-z0-9_]", "_", name[:-3])} for p, name in selected]
        analysis = analyze(dotnet, jobs, work)
        records, argv = [], []
        for (p, name), pin, report in zip(selected, original, analysis, strict=True):
            generated = fixtures / name
            require(report["file"] == name and digest(p) == pin and
                    bool(report["targets"]) == generated.is_file(), f"inconsistent analysis {name}")
            ordered = sorted(report["targets"], key=lambda t: t["entry"].split("::"))
            item = {"source": str(p), "source_sha256": pin, "targets": ordered}
            if report["targets"]:
                item.update(fixture=name, fixture_sha256=digest(generated))
                argv.extend(["--cases", "cases/" + name])
            else:
                item["excluded"] = "no eligible public static int(int) entry"
            records.append(item)
        rows = targets(records)
        write_csv(root / "targets.csv", COLUMNS, rows)
        plan = {"format": FORMAT, "sdk": SDK, "runtime": PACK_VERSION, "helper_sha256": digest(HELPER),
                "sources": records, "case_args": argv, "files_sha256": dc.file_hashes(root)}
        if extra:
            plan["implementation_args"] = extra
        dc.save_json(root / "plan.json", plan)
        root.rename(out)
    print("plan", digest(out / "plan.json"), "files", len(argv) // 2, "targets", len(rows),
          "excluded files", len(selected) - len(argv) // 2)
    arguments = [arg if i % 2 == 0 else str(out / arg) for i, arg in enumerate(argv)]
    print(subprocess.list2cmdline([*extra, *arguments]))


def check(args):
    root, pin = args.plan
    root = Path(root).resolve(strict=True)
    files = dc.file_hashes(root)
    require(files.pop("plan.json") == pin, "plan pin")
    plan = union.read_json(root / "plan.json")
    require(plan["format"] == FORMAT and plan["sdk"] == SDK and plan["runtime"] == PACK_VERSION and
            plan["files_sha256"] == files, "changed plan or fixtures")
    rows = targets(plan["sources"])
    union.validate_csv(root / "targets.csv", COLUMNS, rows)
    active = [p for p in plan["sources"] if p["targets"]]
    argv = [arg for p in active for arg in ("--cases", "cases/" + p["fixture"])]
    require(argv == plan["case_args"], "case argument order")
    batch, sha = args.batch
    directory = Path(batch).resolve(strict=True)
    report = union.read_batch(directory, sha)
    require(len(active) == len(report["cases"]), "omitted or added fixture")
    images = union.local_images(directory, report, args.dotnet)
    actual = [arg for p in images[len(dc.ASSEMBLIES):]
              for arg in ("--implementation", p.name, report["inputs_sha256"][p.name])]
    require(actual == plan.get("implementation_args", []), "changed implementation list")
    for item, case in zip(active, report["cases"], strict=True):
        name = item["fixture"]
        require(PureWindowsPath(case["source"]).name == name and
                files["cases/" + name] == item["fixture_sha256"] == case["source_sha256"] ==
                report["files_sha256"][case["folder"] + "/priority/" + name], "changed fixture or order")
        entries = [target["entry"] for target in item["targets"]]
        require(case["status"] == "passed" and case["entries"] == entries and
                case["rows"] == len(entries) * dc.priority.SAMPLES, "failed or unexpected entries in " + name)
        work = directory / case["folder"] / "priority"
        with (work / "srm.out").open(encoding="utf-8-sig") as stream:
            decoded = [row["caller"] for row in map(json.loads, stream)
                       if row["suite"] == "priority" and row.get("entry")]
        require(sorted(decoded) == sorted(entries) and union.check_clients(work, case, images) == entries,
                "target, SRM or host mismatch in " + name)
    print("matched", len(active), "fixtures", len(rows), "targets", sha)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    plan = commands.add_parser("plan")
    plan.add_argument("--dotnet", type=Path, default=shutil.which("dotnet"))
    plan.add_argument("--cases", action="append", type=Path, required=True,
                      help="independent .cs or .cs.in file, or a directory of them, repeatable")
    plan.add_argument("--implementation", action="append", nargs=2, default=[], metavar=("DLL", "SHA256"))
    plan.add_argument("--out", type=Path, required=True)
    verify = commands.add_parser("check")
    verify.add_argument("--dotnet", type=Path, default=shutil.which("dotnet"))
    for option in ("plan", "batch"):
        verify.add_argument("--" + option, nargs=2, required=True, metavar=("DIR", "SHA256"))
    args = parser.parse_args()
    return prepare(args) if args.command == "plan" else check(args)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, KeyError, ValueError, TypeError, subprocess.SubprocessError) as exc:
        sys.exit(f"Direct-case planning rejected: {exc}")
