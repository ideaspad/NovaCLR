"""R1 Windows x64 diagnostic. Run in a Developer PowerShell, Python 3.11+.

python -B tests/kernel/cost/run.py collect --build RELEASE_NINJA_DIR --dotnet DOTNET_EXE --host LAB --out NEW_DIRECTORY
python -B tests/kernel/cost/run.py verify NEW_DIRECTORY/report.json

Collection needs MSVC x64, PowerShell 7 and SDK 10.0.403 with runtime and
reference pack 10.0.14. Replay needs only Python. Exit 0 on success, 1 on
failed collection or replay, 2 for command-line errors. Retain failed output
and use a fresh directory for each run. Only report.json is for sharing.

BM-102 starts after file reads and query, ends before memory sampling and close.
BM-101 is a batch mean including the ABI, with separate empty and C controls.
BM-103 uses a second image for instrumented preparation. Capacity counts only
the three slot vectors. Process peak working set is not a VM allocation peak.
"""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import re
import shutil
from statistics import median
import subprocess
import sys
import uuid

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SUITE = "novaclr-r1-slot-win64-v1"
DRIVERS = ("host.c", "work.cpp", "run.py", "Oracle.cs")
INPUTS = {
    "KernelCases.dll": "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3",
    "Probe.dll": "414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95",
    "Work.dll": "4bb554b0add29d79f822b8e2c8172a2ce78af173c8c1c5f8a611453fbd79f6be",
}
FILES = {*INPUTS, "Work.cs", "Oracle.dll", "novaclr.lib", "api.h", "host.exe", "work.exe",
         "csc.dll", "cl.exe", *DRIVERS}
PATHS = ("single", "pair", "empty", "native", "interp", "short", "dense")
START = ("create", "load", "release_input", "seal", "resolve", "first", "second", "total")
WORK = ("resolve", "first", "resolve_again", "second", "instrumented_prepare")
FLAGS = ["/nologo", "/W4", "/WX", "/utf-8", "/MD", "/O2", "/GL-", "/DNDEBUG"]
NOT_MEASURED = ["disk cold start", "VM-only peak", "cache hit count", "GC", "frame time", "AOT",
                "other VM performance", "CPU frequency and temperature", "background load"]


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def hash_file(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def plan():
    rng = random.Random(37)
    for cycle in range(1, 11):
        paths = list(PATHS if cycle <= 7 else PATHS[:2])
        rng.shuffle(paths)
        for path in paths:
            yield cycle, path


def corpus():
    lines = ["public static class Work", "{"]
    for i in range(128):
        lines.append(f"    public static int Short{i}(int x) => unchecked(x + {1000 + i});")
        lines.append(f"    public static int Dense{i}(int x) {{")
        for k in range(8):
            lines.append(f"        if (x < {1001 + k}) return {2000 + 10*i + k};")
        lines.append(f"        return {2008 + 10*i};")
        lines.append("    }")
    return "\n".join([*lines, "}", ""])


def check_methods(path, rows):
    dense = path == "dense"
    offsets = ([14*j + k for j in range(8) for k in (0, 1, 6, 8, 13)] + [112, 117]
               if dense else [0, 1, 6, 7])
    blocks = 17 if dense else 1
    check(len(rows) == 128, "method count")
    for i, row in enumerate(rows):
        name = f"{path.capitalize()}{i}"
        result = 2000 + i * (10 if dense else 1) + i % 9
        steps = 3 * min(i % 9 + 1, 8) + 2 if dense else 4
        check(row["name"] == name and row["values"] == [result] * 3, f"{name} output")
        check(row["il_offsets"] == offsets and row["blocks"] == blocks and
              row["il_bytes"] == offsets[-1] + 1 and row["steps"] == steps, f"{name} IL")
        # Pinned to the R1 x64 IR and short records for this specific corpus.
        n = len(offsets)
        check(row["ir_bytes"] == n * 20 + blocks * 12 and row["code_bytes"] == n * 8 and
              row["side_bytes"] == n * 4 and row["capacity_bytes"] >= n * 12, f"{name} bytes")
        for key in ("verify_ns", "encode_ns", "execute_ns"):
            check(type(row[key]) is int and row[key] >= 0, f"{name} time")


def check_sample(path, sample):
    if path in ("empty", "native", "interp"):
        xs = [-2**31, -1, 0, 1, 4, 10, 11, 2**31-1]
        expected = sum(xs if path == "empty" else [min(max(x, 0), 10) for x in xs]) * 8192
        for key in ("warmup", "sample"):
            batch = sample[key]
            check(batch["calls"] == 65536 and batch["sum"] == expected, f"{path} {key} results")
            check(type(batch["ticks"]) is int and batch["ticks"] > 0, f"{path} {key} time")
        return
    check(sample["peak_working_set_bytes"] > 0, "process peak")
    ticks = sample["ticks"]
    startup = path in ("pair", "single")
    check(set(ticks) == set(START if startup else WORK), "timed stages")
    # A sub-tick stage may be zero. Keep its raw value and flag low resolution
    # in the summary. Never use single-call ticks to estimate throughput.
    check(all(type(t) is int and t >= 0 for t in ticks.values()), "QPC ticks")
    if startup:
        check(ticks["total"] == sum(ticks[k] for k in START[:-1]) and
              ticks["load"] > 0 and ticks["first"] > 0, "startup time")
        check(sample["results"] == [4, 10], "startup results")
    else:
        check(min(ticks.values()) > 0 and sample["stable_handles"] == 128 and
              sample["budget"] == 64, "work batch")
        check_methods(path, sample["methods"])


def verify(data):
    check(data["suite"] == SUITE and data["backend"] == "novaclr-slot-interpreter" and
          data["configuration"] == "Release" and data["clock"] == "QPC", "execution identity")
    check(data["unmeasured"] == NOT_MEASURED and data["driver_flags"] == FLAGS, "scope")
    check(re.fullmatch(r"[A-Za-z0-9_-]{1,32}", data["host"]) and data["revision"] and
          data["cache"] == "fresh process, disk uncontrolled", "environment")
    hashes = data["sha256"]
    check(set(hashes) == FILES and all(re.fullmatch("[a-f0-9]{64}", h) for h in hashes.values()),
          "artifact inventory")
    check(all(hashes[k] == v for k, v in INPUTS.items()), "input hashes")
    check(hashes["Work.cs"] == hashlib.sha256(corpus().encode()).hexdigest(), "work source")
    runs = data["processes"]
    check(len(runs) == len(set(r["run_id"] for r in runs)) == len(list(plan())), "process count")
    hz = runs[0]["raw"]["hz"]
    check(type(hz) is int and hz > 0, "QPC frequency")
    for row, (cycle, path) in zip(runs, plan(), strict=True):
        check((row["cycle"], row["path"]) == (cycle, path) and
              re.fullmatch(r"[0-9a-f]{32}", row["run_id"]), "run identity or order")
        check(row["raw"]["hz"] == hz, "inconsistent QPC frequency")
        check_sample(path, row["raw"])


def controls(data):
    # Reject modified in-memory values without writing over raw observations.
    rows = {r["path"]: r["raw"] for r in data["processes"]}
    method = rows["dense"]["methods"][-1]
    cases = [(data, "backend"), (data["sha256"], "Work.dll"), (rows["pair"], "results"),
             (rows["single"]["ticks"], "total"), (rows["interp"]["sample"], "sum"),
             (rows["native"]["warmup"], "calls"), (rows["short"], "stable_handles"),
             (method, "values"), (method, "steps"), (method, "blocks"), (method, "il_offsets"),
             (method, "code_bytes"), (method, "side_bytes"), (method, "ir_bytes")]
    for record, key in cases:
        original = record[key]
        record[key] = -1 if isinstance(original, int) else "bad"
        try:
            verify(data)
        except ValueError:
            continue
        finally:
            record[key] = original
        raise ValueError(f"accepted modified {key}")
    print(f"replay and {len(cases)} rejection checks OK")


def summary(data):
    print(f"{SUITE}, independent process medians, diagnostic only")
    for path in PATHS:
        rows = [r["raw"] for r in data["processes"] if r["path"] == path]
        hz = rows[0]["hz"]
        if path in ("empty", "native", "interp"):
            ns = median(r["sample"]["ticks"] for r in rows) * 1e9 / hz / 65536
            print(f"BM-101 {path}: {ns:.3f} ns/op")
            continue
        peak = max(r["peak_working_set_bytes"] for r in rows)
        startup = path in ("pair", "single")
        print(f"BM-{102 if startup else 103} {path}: max process peak {peak} bytes")
        for key in START if startup else WORK:
            values = [r["ticks"][key] for r in rows]
            us = median(values) * 1e6 / hz
            if startup:
                print(f"  {key} {us:.3f} us, {sum(t <= 2 for t in values)}/{len(rows)} <= 2 ticks")
            else:
                print(f"  {key} {us/128:.3f} us/method")
        if not startup:
            for key in ("verify_ns", "encode_ns", "ir_bytes", "code_bytes", "side_bytes", "capacity_bytes"):
                total = median(sum(m[key] for m in r["methods"]) for r in rows)
                print(f"  {key} {total} per batch of 128")


def run(work, *cmd):
    with (work / "build.log").open("ab") as log:
        log.write((Path(cmd[0]).name + "\n").encode())
        log.flush()
        subprocess.run(cmd, cwd=work, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=300)


def stage(work, build, dotnet):
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    check("CMAKE_BUILD_TYPE:STRING=Release" in cache and "CMAKE_GENERATOR:INTERNAL=Ninja" in cache,
          "requires Release Ninja build")
    source = Path(next(s.split("=", 1)[1] for s in cache if s.startswith("CMAKE_HOME_DIRECTORY:INTERNAL=")))
    sdk = dotnet.parent
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    cl = Path(shutil.which("cl.exe") or "missing")
    check(cl.is_file() and csc.is_file() and ref.is_dir(), "need MSVC, SDK 10.0.403, ref 10.0.14")
    for key in DRIVERS:
        shutil.copyfile(HERE / key, work / key)
    shutil.copyfile(build / "novaclr.lib", work / "novaclr.lib")
    include = work / "include/novaclr"
    include.mkdir(parents=True)
    shutil.copyfile(source / "include/novaclr/api.h", include / "api.h")
    run(work, "pwsh", "-NoProfile", "-File", HERE.parent / "reference/verify.ps1",
        "-Dotnet", dotnet, "-OutDir", work / "reference")
    shutil.copyfile(work / "reference/original/KernelCases.dll", work / "KernelCases.dll")
    shutil.copyfile(work / "reference/Probe.dll", work / "Probe.dll")
    (work / "Work.cs").write_bytes(corpus().encode())
    compiler = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-optimize+",
                "-deterministic+", "-warnaserror+", *(f"-r:{dll}" for dll in sorted(ref.glob("*.dll")))]
    run(work, *compiler, "-target:library", "-out:Work.dll", "Work.cs")
    for file, expected in INPUTS.items():
        check(hash_file(work / file) == expected, f"unexpected {file}")
    run(work, *compiler, "-target:exe", "-out:Oracle.dll", *(f"-r:{dll}" for dll in INPUTS), "Oracle.cs")
    shutil.copyfile(work / "reference/original/Reference.runtimeconfig.json", work / "Oracle.runtimeconfig.json")
    run(work, dotnet, "Oracle.dll")
    run(work, cl, *FLAGS, "/std:c11", "/Iinclude", "host.c", "novaclr.lib", "psapi.lib", "bcrypt.lib")
    run(work, cl, *FLAGS, "/std:c++17", "/EHsc", "/Iinclude", "/I", source / "src",
        "work.cpp", "novaclr.lib", "psapi.lib", "bcrypt.lib")
    files = {name: work / name for name in FILES}
    files.update({"api.h": include / "api.h", "csc.dll": csc, "cl.exe": cl})
    return {key: hash_file(files[key]) for key in sorted(files)}


def revision():
    if not (ROOT / ".git").exists() or not shutil.which("git"):
        return "source snapshot"
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, timeout=30).decode().strip()
    changes = subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT, timeout=30)
    return head + (" + local changes" if changes else "")


def collect(args):
    check(os.name == "nt" and platform.machine().lower() in ("amd64", "x86_64") and
          os.environ.get("VSCMD_ARG_TGT_ARCH") == "x64", "requires Windows x64 MSVC environment")
    check(re.fullmatch(r"[A-Za-z0-9_-]{1,32}", args.host), "use a short anonymous host label")
    work = args.out.resolve()
    check(not work.is_relative_to(ROOT), "choose a new output directory outside the repository")
    work.mkdir(parents=True, exist_ok=False)
    print(f"logs and raw samples: {work}", flush=True)
    hashes = stage(work, args.build.resolve(), Path(shutil.which(args.dotnet) or args.dotnet).resolve())
    rows = []
    data = dict(suite=SUITE, backend="novaclr-slot-interpreter", configuration="Release",
                created_utc=datetime.now(timezone.utc).isoformat(), host=args.host, revision=revision(),
                windows=platform.version(), cpu=platform.processor(), msvc=os.getenv("VCToolsVersion"),
                driver_flags=FLAGS, clock="QPC", cache="fresh process, disk uncontrolled",
                unmeasured=NOT_MEASURED, sha256=hashes, processes=rows)
    for cycle, path in plan():
        exe = work / ("work.exe" if path in ("short", "dense") else "host.exe")
        log = work / f"{cycle:02}-{path}.json"
        with log.open("xb") as output, log.with_suffix(".err").open("xb") as errors:
            subprocess.run([exe, path], cwd=work, stdout=output, stderr=errors, check=True, timeout=60)
        sample = json.loads(log.read_bytes())
        check_sample(path, sample)
        rows.append(dict(cycle=cycle, path=path, run_id=uuid.uuid4().hex, raw=sample))
    check(hash_file(args.build / "novaclr.lib") == hashes["novaclr.lib"], "build changed during collection")
    verify(data)
    report = work / "report.json"
    with report.open("x", encoding="utf-8") as stream:
        json.dump(data, stream, separators=(",", ":"))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="mode", required=True)
    gather = sub.add_parser("collect")
    gather.add_argument("--build", type=Path, required=True)
    gather.add_argument("--out", type=Path, required=True)
    gather.add_argument("--host", required=True)
    gather.add_argument("--dotnet", default="dotnet")
    sub.add_parser("verify").add_argument("report", type=Path)
    args = parser.parse_args()
    report = collect(args) if args.mode == "collect" else args.report
    data = json.loads(report.read_bytes())
    verify(data)
    controls(data)
    summary(data)


if __name__ == "__main__":
    try:
        main()
    except (KeyError, TypeError, OSError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"R1 cost diagnostic failed: {exc}")
