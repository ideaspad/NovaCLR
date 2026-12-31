"""Check a local joint.py pair and its per-input replays. Never a release verdict."""

import argparse
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from joint import command, inputs, outputs, snapshot, tasks
from observe import CONFIGS, FRAMEWORK, MAX, MODES, SHAPES, check, compare, expected, sha


def records(path):
    return [json.loads(line) for line in path.read_text(encoding="utf-8-sig").splitlines()]


def read_csv(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def values(path):
    return path.read_bytes().splitlines()


def linked(folder, cfg, lib):
    checks = {"original": ["consumer-build"], "novel": ["consumer"], "fill": ["consumer", "internal"],
              "collections": ["compile"], "capabilities": ["installed-link", "omitted-link"],
              "all": ["consumer"], "assignment": ["consumer"], "resize": ["consumer"]}
    name = folder.name.split("-")[0]
    if name in ("clone", "termination"):
        rows = read_csv(folder / ("hashes.csv" if name == "clone" else "inputs.csv"))
        check(any(Path(r["Path"]) == lib and r["Hash"].lower() == sha(lib) for r in rows), f"{folder}: library")
    if name in checks:
        rows = records(folder / "commands.jsonl")
        for build in checks[name]:
            row, = (r for r in rows if r["Name"] == build)
            args = row["Arguments"]
            libs = [Path(v) for v in args if v.lower().endswith("novaclr.lib")]
            flag = "/MDd" if cfg == "Debug" else "/MD"
            check(not row["TimedOut"] and row["ExitCode"] == 0 and libs == [lib] and flag in args,
                  f"{folder}: compilation {build}")


def collections(folder):
    rows = read_csv(folder / "microsoft.stdout")
    keys = [("Dispatch", 7), ("Dispatch", -3), ("Empty", 7), ("One", 7), ("One", -3),
            ("ListFault", MAX), ("Alternate", 7), ("CursorFault", MAX)]
    check([(r["Method"], int(r["Input"])) for r in rows] == keys, "collection coverage")
    runs = [r for r in records(folder / "commands.jsonl") if r["Tool"] == "trace.exe"]
    check(len(runs) == len(rows), "collection command count")
    for row, run in zip(rows, runs):
        m, x = row["Method"], row["Input"]
        tag = f"{m}-{x}"
        check(run["Name"] == tag and run["Arguments"] == [m, x] and not run["TimedOut"] and run["ExitCode"] == 0,
              f"collection command {tag}")
        samples = read_csv(folder / f"{tag}.stdout")
        check([s["Mode"] for s in samples] == ["fresh", "reuse", "rebuild"], tag)
        for sample in samples:
            loops = 2 if m == "Alternate" else 1
            check(sample["Result"] == row["Result"] and int(sample["Stress"]) > 0 and
                  all(int(sample[field]) == loops for field in ("GetEnumerator", "Dispose", "Cleanups")) and
                  int(sample["Handlers"]) == int(m.endswith("Fault")), f"collection result {tag}")


def check_clone(clone):
    samples = values(clone / "samples.txt")
    observed = values(clone / "observed.txt")
    check(len(samples) == 10 and [b" ".join(line.split()[:3]) for line in observed] == samples, "clone outputs")
    check([line.split()[:2] for line in samples] == [[kind, n] for kind in b"Class Numbers Empty References Batches".split()
                                                      for n in (b"7", b"-3")], "clone inputs")
    for line in observed:
        raw = line.startswith((b"Numbers ", b"Empty "))
        polls = 0 if raw else (2 if line.startswith(b"Batches ") else 1)
        check(f"bulk={int(not raw)} move={int(raw)} polls={polls} ".encode() in line, "clone branches")


def specialized(result, cfg, failures):
    folder = result / f"original-{cfg}"
    oracle = values(folder / "expected.csv")
    check(len(oracle) == 12 and oracle[-4:-2] == [b"8,Fill,41,42", b"9,Dispatch,7,8"], "framework inputs")
    check(oracle == values(folder / "forward.stdout") == values(folder / "reverse.stdout"), "framework order")
    collections(result / f"collections-{cfg}")
    tag = f"clone-{cfg}"
    if tag in failures:
        # PowerShell creates no observed.txt when the first call is refused.
        # Keep the failed script in the final verdict and verify unrelated evidence.
        print(tag, "failed, no clone credit")
    else:
        check_clone(result / tag)
    rows = read_csv(result / f"capabilities-{cfg}" / "results.csv")
    check([r["Test"] for r in rows] == [f"{variant}-{name}" for variant in ("installed", "omitted")
                                        for name in ("NumberFill", "NestedFill")] and
          all(r["Passed"] == "True" for r in rows), "capabilities")
    for role in ("Transfer.dll", "Reference.dll", "microsoft.stdout"):
        check(sha(result / f"assignment-{cfg}" / role) == sha(result / f"resize-{cfg}" / role), "resize drift")


def verify_replay(result, obs, dn):
    commands = records(obs / "commands.jsonl")
    by_name = {r["name"]: r for r in commands}
    check(len(commands) == len(by_name) == 238, "expected 232 observations and six Microsoft executions")

    def output(name, source, cmd):
        r = by_name[name]
        check(r["cwd"] == str(source) and r["command"] == list(map(str, cmd)) and
              r["executable"] == sha(cmd[0]), f"{name}: command drift")
        for ext in ("stdout", "stderr"):
            check(sha(obs / f"{name}.{ext}") == r[ext], f"{name}: {ext} changed")
        return r["code"], (obs / f"{name}.stdout").read_bytes()

    rows = []
    for cfg in CONFIGS:
        for group in SHAPES:
            folder = result / f"{group}-{cfg}"
            oracle = "Oracle.dll" if group == "fill" else "Reference.dll"
            code, data = output(f"reference-{group}-{cfg}", folder, [dn, oracle])
            check(code == 0 and data.splitlines() == values(folder / "microsoft.stdout"), "oracle drift")
            for m, x, y in expected(group, data):
                for mode in MODES if group == "fill" else ("abi",):
                    name = f"{group}-{cfg}-{m}-{x}-{mode}"
                    cmd = [folder / "consumer.exe", m] if mode == "abi" else [folder / "trace.exe", m, mode]
                    code, data = output(name, folder, cmd + [x])
                    match = compare(code, data, m, x, y)
                    rows.append(dict(cfg=cfg, group=group, method=m, input=x, mode=mode, expected=y,
                                     exit="" if code is None else str(code), match=str(match), prefix=name))
    check(rows == read_csv(obs / "rows.csv"), "replay table does not match raw evidence")
    return sum(row["match"] != "True" for row in rows)


def check_jobs(source, result, cfg, source_files, jobs, hashes, lib, managed, failures, dotnet):
    manifest = result / f"source-{cfg}.json"
    check(json.loads(manifest.read_text(encoding="utf-8")) == source_files, "source changed")
    rows = records(result / f"commands-{cfg}.jsonl")
    check(len(rows) == len(jobs), "script denominator changed")
    for row, (name, script, args) in zip(rows, jobs):
        tag = f"{name}-{cfg}"
        folder = result / tag
        check(row["tag"] == tag and row["command"] == command(source, script, args, folder)
              and row["source"] == sha(manifest) and not row["changed"] and row["inputs"] == hashes, tag)
        check(row["stdout"] == sha(result / f"{tag}.stdout") and row["stderr"] == sha(result / f"{tag}.stderr")
              and row["outputs"] == outputs(folder), f"{tag}: artifact drift")
        if row["code"] != 0:
            failures.append(tag)
        linked(folder, cfg, lib)
        if name == "required":
            data = read_csv(folder / "inputs.csv")
            check(any(Path(r["Path"]) == lib and r["Hash"].lower() == sha(lib) for r in data), tag)
            continue
        if name == "calls":
            check(sha(folder / "Calls.dll") == "f8e111821fbd452fdf41fd7617db4540e3b5cb05d737755612df4401c6de5e7c",
                  "wrong Calls.dll")
            continue
        files = {p.name: sha(p) for p in folder.glob("*.dll")}
        check(files and files == managed.setdefault(name, files), f"{tag}: .NET input drift")
        for file in FRAMEWORK:
            if file in files:
                check(files[file] == hashes[str(dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14" / file)],
                      f"{tag}: framework mismatch")


def pair(source, work, dotnet, result, obs):
    source_files = snapshot(source)
    managed = {}
    failures = []
    for cfg in CONFIGS:
        lib = work / f"sdk-{cfg}/lib/novaclr.lib"
        check_jobs(source, result, cfg, source_files, list(tasks(source, work, dotnet, cfg)),
                   inputs(source, work, dotnet, cfg), lib, managed, failures, dotnet)
        specialized(result, cfg, failures)
        print(cfg, "source", sha(result / f"source-{cfg}.json"), "archive", sha(lib))
    count = verify_replay(result, obs, dotnet)
    print("Script failures:", failures, "individual mismatches:", count, "/ 232")
    return 3 if failures or count else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("source", "work", "dotnet", "result", "obs"):
        parser.add_argument("--" + arg, type=lambda x: Path(x).resolve(), required=True)
    use = parser.parse_args()
    raise SystemExit(pair(use.source, use.work, use.dotnet, use.result, use.obs))
