"""Run separate TEST-078 argument and exception diagnostics on one installed pair."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys


CONFIGS = ("Debug", "Release")
SUITES = ("arguments", "index", "snapshot")
PROFILES = ("default", "r9-c2")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def require(ok, context):
    if not ok:
        raise ValueError(context)


def fixtures(root):
    names = ["coverage/csharp/host.c", "coverage/csharp/observe.py", "coverage/csharp/reference.py",
             "arguments/run.py", "arguments/Inventory.cs", "arguments/Ledger.cs", "arguments/Oracle.cs",
             "error_behavior/run.py", "error_behavior/fault_reference.py", "error_behavior/Cases.cs",
             "error_behavior/Oracle.cs"]
    return {name: sha(root / name) for name in names}


def identity(prefix):
    return {str(prefix / f): sha(prefix / f) for f in ("include/novaclr/api.h", "lib/novaclr.lib")}


def check_result(tag, folder, reference, prefixes, code, profile="default"):
    report = read(folder / "summary.json")
    require(report.get("profile", "default") == profile and ("profile" in report) == (profile != "default"),
            f"{tag} profile mismatch")
    manifest = reference / ("manifest.json" if tag == "arguments" else "reference.json")
    data = read(manifest)
    require(report["reference"] == sha(manifest) and data["executor"] == "Microsoft .NET"
            and data["runtime"] == "10.0.14" and data["sdk"] == "10.0.403", "Changed reference")
    if tag == "arguments":
        key, count, cfg = "observations", 320, "abi_configuration"
    else:
        count = 2 * sum(len(items) for items in data["events"].values())
        require(count == report["scenarios_per_configuration"] == 34 and data["observer"] == report["observer"] == tag,
                "Changed exception matrix")
        key, cfg = "events", "configuration"
    framework = {"System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"}
    if tag == "snapshot":
        framework.add("System.Memory.dll")
    require(set(report["framework"]) == framework, "Changed framework set")
    transcripts = {}
    for mode, prefix in prefixes.items():
        directory = folder / mode
        build = read(directory / "build.json")
        for name, digest in identity(prefix).items():
            require(build["inputs"][name] == digest, f"{tag} {mode} wrong SDK")
        require(build["host"] == sha(directory / "host.exe"), "Different host")
        require(all(sha(directory / f) == v for f, v in report["framework"].items()), "Different framework")
        result = report["results"][mode]
        log = directory / (key + ".jsonl")
        require(result[key] == sha(log), "Transcript digest")
        rows = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
        require(len(rows) == count and Counter(r["verdict"] for r in rows) == result["counts"],
                f"{tag} {mode} incomplete observations")
        for row in rows:
            require(row["executor"] == "NovaCLR" and row.pop(cfg) == mode, "Configuration mismatch")
        if tag == "arguments":
            original = [item for group in data["images"].values() for item in group]
            require(len(original) == count and all(all(r[k] == v for k, v in item.items())
                    for r, item in zip(rows, original, strict=True)), "Argument request drift")
        else:
            expected = [(optimization, case, event) for optimization in CONFIGS
                        for case, events in data["events"].items() for event in events]
            require([(r["optimization"], r["case"], r["expected"]) for r in rows] == expected,
                    "Exception scenario drift")
            require(sum(r["behavior_matched"] for r in rows) == result["behavior_matched"],
                    "Incorrect partial behavior count")
        transcripts[mode] = rows
    parity = transcripts["Debug"] == transcripts["Release"]
    passed = parity and all(r["counts"] == {"match": count} for r in report["results"].values())
    require(report["parity"] is parity and report["passed"] is passed and code == (0 if passed else 1),
            "Inconsistent runner status")
    return dict(reference=sha(manifest), summary=sha(folder / "summary.json"), parity=parity, passed=passed,
                per_configuration=count, counts={k: v["counts"] for k, v in report["results"].items()})


def run(output, root, work, reuse, seeds, profile="default"):
    require(profile in PROFILES, f"Unsupported profile {profile}")
    prefixes = {cfg: work / f"sdk-{cfg}" for cfg in CONFIGS}
    snapshots = {mode: identity(p) for mode, p in prefixes.items()}
    require(len({sha(p / "lib/novaclr.lib") for p in prefixes.values()}) == 2, "Repeated library")
    require(len({sha(p / "include/novaclr/api.h") for p in prefixes.values()}) == 1, "Mixed headers")
    sources = fixtures(root)
    if reuse:
        require(not seeds, "Choose existing references or a previous suite")
        previous = read(reuse / "extensions.json")
        require(previous["fixtures"] == sources, "Fixture revision changed")
    output.mkdir(parents=True)
    results = {}
    for tag in SUITES:
        driver = "arguments" if tag == "arguments" else "error_behavior"
        folder = output / tag
        seeded = tag in seeds or (reuse and "seed" in previous["results"][tag])
        relative = Path(f"{tag}-reference") if seeded else Path(tag) / "reference"
        reference = (reuse or output) / relative
        command = [sys.executable, "-B", root / driver / "run.py", folder]
        for cfg, prefix in prefixes.items():
            command += ["--" + cfg.lower(), prefix]
        if tag != "arguments":
            command += ["--observer", tag]
        if profile != "default":
            command += ["--profile", profile]
        if reuse or tag in seeds:
            command += ["--reuse", reference]
        record = dict(command=list(map(str, command)))
        try:
            if tag in seeds:
                # Drivers require a fresh result folder. Keep a private reference
                # copy beside it, retaining the exact input files for later runs.
                shutil.copytree(seeds[tag], reference)
                record["seed"] = str(seeds[tag])
            if reuse:
                manifest = reference / ("manifest.json" if tag == "arguments" else "reference.json")
                require(previous["results"][tag]["reference"] == sha(manifest), f"Changed {tag} reference")
            with (output / f"{tag}.stdout").open("xb") as out, (output / f"{tag}.stderr").open("xb") as err:
                code = subprocess.run(command, stdout=out, stderr=err, timeout=1800).returncode
            record["code"] = code
            record.update(check_result(tag, folder, reference, prefixes, code, profile))
        except (OSError, KeyError, ValueError, TypeError, subprocess.TimeoutExpired) as error:
            record["error"] = str(error)
        results[tag] = record
        print(tag, record.get("error", record.get("counts")), flush=True)
    require(snapshots == {mode: identity(p) for mode, p in prefixes.items()} and fixtures(root) == sources,
            "Build inputs or fixture changed")
    payload = dict(installations=snapshots, fixtures=sources, results=results)
    if profile != "default":
        payload["profile"] = profile
    with (output / "extensions.json").open("x", encoding="utf-8") as report:
        json.dump(payload, report, indent=2)
    if any("error" in r for r in results.values()):
        return 2
    return 0 if all(r["passed"] for r in results.values()) else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--work", required=True, type=Path, help="Parent of sdk-Debug and sdk-Release")
    parser.add_argument("--fixtures", type=Path, default=Path(__file__).resolve().parents[1],
                        help="Directory containing arguments, coverage/csharp and error_behavior")
    parser.add_argument("--reuse", type=Path, help="First run generating all three Microsoft references")
    parser.add_argument("--profile", choices=PROFILES, default="default",
                        help="Host capability profile (default or r9-c2)")
    for tag in SUITES:
        parser.add_argument(f"--{tag}-reference", type=Path, help=f"Existing Microsoft {tag} reference")
    args = parser.parse_args()
    try:
        seeds = {tag: path.resolve() for tag in SUITES if (path := getattr(args, tag + "_reference"))}
        raise SystemExit(run(args.output.resolve(), args.fixtures.resolve(), args.work.resolve(),
                             args.reuse.resolve() if args.reuse else None, seeds, args.profile))
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.error(str(error))
