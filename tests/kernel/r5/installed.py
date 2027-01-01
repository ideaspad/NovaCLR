"""Run or audit TASK-077 from two trusted installed SDKs, independent of build directory layout."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import re
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import joint
import pair
import tail
from observe import CONFIGS, check, observe, sha

FOCUSED = ("fill", "collections", "all", "assignment")
OPERATIONS = dict(MoveBytes="CopyData", MoveReferences="CopyReference", PollGc="CopyReference",
                  AtomicExchange="Swap", AtomicCompareExchange="SwapIf", AtomicExchangeAdd="Add",
                  AtomicBarrier="Fence")
FRAMEWORK = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}


def plan(a, cfg):
    sdk = getattr(a, cfg.lower())
    profile = getattr(a, "profile", "default")
    tasks = list(joint.installed_tasks(a.source, sdk, a.dotnet, cfg, a.cases, a.probe, profile))
    if a.array_dispatch:
        tasks = [job for job in tasks if job[0] in FOCUSED]
        check(tuple(job[0] for job in tasks) == FOCUSED, "Changed diagnostic scope")
    else:
        tasks.append(("required", "bcl/verify_required.ps1", [
            "-Prefix", sdk, "-Dotnet", a.dotnet, "-Configuration", cfg, "-SourceRoot", a.source]))
    hashes = joint.installed_inputs(a.source, sdk, a.dotnet, a.cases, a.probe)
    return dict(sdk=sdk, tasks=tasks, hashes=hashes)


def paths(a):
    fx = a.dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
    check(all(sha(fx / name) == digest for name, digest in FRAMEWORK.items()), "Framework bytes changed")
    plans = {cfg: plan(a, cfg) for cfg in CONFIGS}
    libs = {cfg: group["sdk"] / "lib/novaclr.lib" for cfg, group in plans.items()}
    check(len({sha(p) for p in libs.values()}) == 2, "Expected distinct Debug and Release archives")
    for cfg, lib in libs.items():
        digest = getattr(a, cfg.lower() + "_sha256")
        if digest is not None:
            check(sha(lib) == digest.lower(), f"{cfg}: wrong archive")
    return plans, libs


def capture(a):
    plans, libs = paths(a)
    a.out.mkdir(parents=True)
    work = a.out / "joint"
    with ThreadPoolExecutor(max_workers=2) as pool:
        submitted = [pool.submit(joint.run_jobs, a.source, work, cfg, job["hashes"], job["tasks"])
                     for cfg, job in plans.items()]
        for task in submitted:
            task.result()  # Per-script failures are retained, then independently counted below.
    if not a.array_dispatch:
        fx = a.dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
        tail.installed_tail(a.source, libs, fx, a.out / "tail")
    observe(work, a.dotnet, a.out / "obs")


def check_required(folder, cfg, lib):
    rows = pair.read_csv(folder / "results.csv")
    cases = [f"{op}-{variant}" for op in OPERATIONS for variant in ("installed", "omitted")]
    check([r["Case"] for r in rows] == cases and all(r["Passed"] == "True" for r in rows),
          "Required operation checks")
    for record in pair.read_csv(folder / "inputs.csv"):
        check(sha(Path(record["Path"])) == record["Hash"].lower(), "Required operation input changed")
    transfer = folder / "transfer"
    cmds = pair.records(transfer / "commands.jsonl")
    reference = pair.read_csv(transfer / "microsoft.stdout") + pair.read_csv(transfer / "oracle-run.stdout")
    for name in cases:
        op, mode = name.split("-")
        method = OPERATIONS[op]
        omitted = mode == "omitted"
        link, = (r for r in cmds if r["Name"] == name + "-link")
        archives = [Path(arg) for arg in link["Arguments"] if arg.lower().endswith("novaclr.lib")]
        objects = [arg for arg in link["Arguments"] if arg.lower().endswith(".obj")]
        check(not link["TimedOut"] and link["ExitCode"] == 0 and archives == [lib]
              and objects == ([op + ".obj"] if omitted else [])
              and ("/MDd" if cfg == "Debug" else "/MD") in link["Arguments"], name)
        run, = (r for r in cmds if r["Name"] == name)
        check(not run["TimedOut"] and run["ExitCode"] == int(omitted) and run["Tool"] == name + ".exe"
              and run["Arguments"] == [method, "37", "-5"], name)
        verify_service(transfer, name, reference)


def verify_service(transfer, name, reference):
    op, mode = name.split("-")
    method = OPERATIONS[op]
    expected = [r for r in reference if r["method"] == method]
    check([r["input"] for r in expected] == ["37", "-5"], f"{name}: oracle inputs")
    output = (transfer / (name + ".stdout")).read_text(encoding="utf-8-sig").splitlines()
    lines = ["method,input,result"]
    if mode == "installed":
        lines.extend(",".join((method, r["input"], r["result"])) for r in expected)
    else:
        errors = (transfer / (name + ".stderr")).read_text(encoding="utf-8-sig").splitlines()
        detail = ("No verified service or managed body" if op.startswith("Move")
                  else "Required CoreLib intrinsic is not bound")
        failure = r"status=8 stage=8 effects=0 token=[a-f0-9]{8} il=[a-f0-9]{8} file=[a-f0-9]{8} steps=0"
        check(detail in errors and sum(bool(re.fullmatch(failure, line)) for line in errors) == 1, name)
    check(output == lines, f"{name}: output changed")


def check_tail(root, libs, fx, source, failures):
    vm = source / "tests/kernel/vm"
    for file in ("CloneReference.cs", "clone_test.cpp", "verify_clone.ps1"):
        check(sha(root / file) == sha(vm / file), f"Tail driver changed: {file}")
    check((root / "CloneCases.cs").read_text(encoding="utf-8") == tail.tail_source(vm / "CloneCases.cs"),
          "Tail source differs from original transformation")
    records = pair.records(root / "commands.jsonl")
    for cfg, item in zip(CONFIGS, records, strict=True):
        folder = root / cfg
        cmd = ["pwsh", "-NoProfile", "-File", root / "verify_clone.ps1", "-Source", source, "-Library", libs[cfg],
               "-Framework", fx, "-OutDir", folder, "-Configuration", cfg]
        check(item["command"] == list(map(str, cmd)) and item["library"] == sha(libs[cfg])
              and item["baseline"] == sha(source / "tests/kernel/vm/CloneCases.cs")
              and item["case"] == sha(root / "CloneCases.cs") and item["artifacts"] == joint.outputs(folder),
              "Tail fixture changed")
        if item["exit"]:
            failures.append(f"tail-{cfg}")
        else:
            pair.check_clone(folder)
    for name in ("Cases.dll", "Oracle.dll", "samples.txt"):
        check(sha(root / "Debug" / name) == sha(root / "Release" / name), "Tail input drift")


def check_managed(work, observations):
    manifest = {}
    for cfg in CONFIGS:
        for group in ("fill", "all", "assignment"):
            folder = work / (group + "-" + cfg)
            managed, oracle = ("FillCases", "Oracle") if group == "fill" else ("Transfer", "Reference")
            options = oracle + ".runtimeconfig.json"
            names = (managed + ".dll", oracle + ".dll", options, *FRAMEWORK)
            hashes = {name: sha(folder / name) for name in names}
            check(hashes == manifest.setdefault(group, hashes) and FRAMEWORK.items() <= hashes.items(),
                  f"{cfg}/{group}: managed drift")
            runtime = json.loads((folder / options).read_text(encoding="utf-8-sig"))["runtimeOptions"]
            check(runtime["rollForward"] == "Disable" and runtime["framework"] == {
                "name": "Microsoft.NETCore.App", "version": "10.0.14"}, "reference version")
    check(manifest == json.loads((observations / "managed.json").read_text(encoding="utf-8")),
          "Replay inputs changed")


def check_calls(work, a, lib):
    folder = work / "calls-Release"
    items = {row["File"]: row["Hash"].lower() for row in pair.read_csv(folder / "hashes.csv")}
    for file in (lib, a.release / "include/novaclr/api.h", a.cases, a.probe):
        check(items[file.name] == sha(file), f"Calls: {file.name}")


def audit(a):
    plans, libs = paths(a)
    source = joint.snapshot(a.source)
    work = a.out / "joint"
    observations = a.out / "obs"
    failures, images = [], {}
    for cfg, job in plans.items():
        pair.check_jobs(a.source, work, cfg, source, job["tasks"], job["hashes"], libs[cfg], images, failures, a.dotnet)
        if a.array_dispatch:
            pair.collections(work / f"collections-{cfg}")
        else:
            pair.specialized(work, cfg, failures)
            if f"required-{cfg}" not in failures:
                check_required(work / f"required-{cfg}", cfg, libs[cfg])
    if not a.array_dispatch:
        check_calls(work, a, libs["Release"])
        check_tail(a.out / "tail", libs, a.dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14", a.source, failures)
    check_managed(work, observations)
    mismatched = pair.verify_replay(work, observations, a.dotnet)
    counts = {}
    for row in pair.read_csv(observations / "rows.csv"):
        key = row["cfg"] + "/" + row["group"]
        count = counts.setdefault(key, dict(total=0, matched=0))
        count["total"] += 1
        count["matched"] += row["match"] == "True"
    summary = dict(scope="array-dispatch" if a.array_dispatch else "joint", failures=failures,
                   observations=counts, total=232, mismatches=mismatched,
                   archives={cfg: sha(p) for cfg, p in libs.items()}, rows=sha(observations / "rows.csv"),
                   commands={cfg: sha(work / f"commands-{cfg}.jsonl") for cfg in CONFIGS},
                   replay=sha(observations / "commands.jsonl"))
    if getattr(a, "profile", "default") != "default":
        summary["profile"] = a.profile
    return summary


def main(a):
    if not a.verify:
        capture(a)
    result = audit(a)
    path = a.out / "installed.json"
    if a.verify:
        check(result == json.loads(path.read_text(encoding="utf-8")), "Installed summary drift")
    else:
        with path.open("x", encoding="utf-8") as stream:
            json.dump(result, stream, indent=2)
    print(json.dumps(result, indent=2))
    if result["failures"] or result["mismatches"]:
        return 3
    return 1 if a.array_dispatch else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("source", "debug", "release", "dotnet", "cases", "probe", "out"):
        parser.add_argument("--" + option, type=lambda p: Path(p).resolve(), required=True)
    parser.add_argument("--array-dispatch", action="store_true", help="Only Fill, collections, All and Assignment")
    parser.add_argument("--profile", choices=joint.PROFILES, default="default",
                        help="Host capability profile (default or r9-c2)")
    for cfg in CONFIGS:
        parser.add_argument("--" + cfg.lower() + "-sha256", help="Expected SHA256 of the installed library")
    parser.add_argument("--verify", action="store_true", help="Recheck saved evidence without running candidates")
    args = parser.parse_args()
    if (args.debug_sha256 is None) != (args.release_sha256 is None):
        parser.error("Provide both library digests or neither")
    try:
        raise SystemExit(main(args))
    except (OSError, ValueError, KeyError, TypeError, IndexError) as error:
        parser.error(str(error))
