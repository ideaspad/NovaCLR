"""NovaCLR benchmark reference and evidence replay. Does not run NovaCLR."""
import argparse
import datetime as dt
import functools
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import shutil
import statistics
import subprocess
import sys
import tempfile
import uuid

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "benchmarks/reference"
SCHEMA = ROOT / "docs/contracts/benchmark.schema.json"
FILES = ("Kernels.cs", "Program.cs", "Reference.csproj")
SUITE = "scalar-game-v1"
SEED = 37
# Operations per batch. The final case counts ticks, not entities.
OPS = {"BM-001": 2097152, "BM-002": 4194304, "BM-003": 2097152,
       "BM-004": 524288, "BM-005": 65536}
PROFILES = {"smoke": (1, 2, 3), "reference": (7, 5, 11)}
BUILD = ["dotnet", "build", "-c", "Release", "--disable-build-servers", "-p:NuGetAudit=false"]
LAUNCH = "dotnet bin/Release/net10.0/Reference.dll CASE OPS SEED WARMUPS BATCHES"


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def signed(x):
    return (x + 2**31) % 2**32 - 2**31


@functools.lru_cache(maxsize=1)
def oracle():
    # For the two periodic inputs, one whole period is a permutation.
    n = OPS["BM-001"]
    branch = sum(min(100, max(0, i - 64)) for i in range(256)) * (n // 256)
    # Compose affine transforms by exponentiation, independently of the C# loop.
    n = OPS["BM-002"]
    x, a, b = SEED, 1664525, 1013904223
    while n:
        if n & 1:
            x = (a * x + b) % 2**32
        a, b = a * a % 2**32, (a + 1) * b % 2**32
        n >>= 1
    delegates = sum(3 * i ^ (i // 4) for i in range(1024)) * (OPS["BM-003"] // 1024)
    n = OPS["BM-004"]
    allocated = n * (n - 1) // 2 + n - 1024
    # Earliest eligible tick instead of decrementing the runtime's counters.
    limit = OPS["BM-005"]
    score, remaining = 0, []
    for entity in range(64):
        tick = (entity + SEED) % 4
        while tick < limit:
            if (tick + SEED - entity) % 8 < 3:
                score += 5
                tick += 3
            else:
                tick += 1
        remaining.append(tick - limit)
    for rest in remaining:
        score = signed(score * 31 + rest)
    return dict(zip(OPS, map(signed, [branch, x, delegates, allocated, score])))


def order(rounds):
    rng = random.Random(SEED)
    for number in range(1, rounds + 1):
        cases = list(OPS)
        rng.shuffle(cases)
        for case in cases:
            yield number, case


def verify(report):
    schema = json.loads(SCHEMA.read_text(encoding="utf8"))
    Draft202012Validator.check_schema(schema)
    Draft202012Validator(schema).validate(report)
    profile = PROFILES[report["mode"]]
    require(tuple(report[k] for k in ("rounds", "warmups", "batches")) == profile, "profile")
    require(report["seed"] == SEED and report["suite"] == SUITE, "case version")
    require(report["build"] == " ".join(BUILD) and report["launch"] == LAUNCH, "commands")
    runs = report["processes"]
    expected = list(order(profile[0]))
    require(len(runs) == len(expected), "incomplete series")
    seen, configs = set(), set()
    for run, (number, case) in zip(runs, expected):
        require(run["run_id"] not in seen, "duplicate run")
        seen.add(run["run_id"])
        require((run["round"], run["case_id"]) == (number, case), "launch order")
        require(run["ops"] == OPS[case], "batch size")
        require(run["framework"].startswith(".NET 10."), "framework")
        configs.add(tuple(run[k] for k in ("framework", "arch", "rid", "frequency")))
        require(len(run["samples"]) == sum(profile[1:]), "sample count")
        for s in run["samples"]:
            require(s["checksum"] == oracle()[case], f"{case}: checksum mismatch")
    require(len(configs) == 1, "mixed environment")


def summary(report):
    verify(report)
    result = {}
    for case, ops in OPS.items():
        medians, allocations, shortest = [], [], []
        for p in report["processes"]:
            if p["case_id"] != case:
                continue
            samples = p["samples"][report["warmups"]:]
            ns = [s["ticks"] * 1e9 / p["frequency"] for s in samples]
            shortest.append(min(ns))
            medians.append(statistics.median(ns) / ops)
            allocations.extend(s["bytes"] / ops for s in samples)
        middle = statistics.median(medians)
        mad = statistics.median(abs(v - middle) for v in medians)
        result[case] = (middle, mad / middle, min(shortest), max(allocations))
    return result


def show(report):
    rows = summary(report)
    print(report["series_id"], report["mode"], report["processes"][0]["framework"])
    print("case      ns/op   MAD%  min_batch_ms   max_B/op    checksum")
    for case, (middle, noise, shortest, alloc) in rows.items():
        dispersion = f"{noise:6.2%}" if report["rounds"] > 1 else "   N/A"
        print(f"{case} {middle:9.3f} {dispersion} {shortest / 1e6:12.3f} "
              f"{alloc:10.3f} {oracle()[case]:12d}")


def compare(before, after):
    left, right = summary(before), summary(after)
    require(before["mode"] == after["mode"] == "reference", "smoke cannot compare")
    require(before["series_id"] != after["series_id"], "same series")
    old_runs = {p["run_id"] for p in before["processes"]}
    require(not any(p["run_id"] in old_runs for p in after["processes"]), "reused runs")
    for k in before:
        if k not in ("processes", "series_id", "created_utc"):
            require(before[k] == after[k], f"incomparable: {k}")
    for k in ("frequency", "arch", "rid", "framework"):
        require(before["processes"][0][k] == after["processes"][0][k], f"incomparable: {k}")
    flags = {}
    for case in left:
        a, b = left[case], right[case]
        ratio = b[0] / a[0]
        flag = "REVIEW" if ratio > 1.05 or b[3] > a[3] else "NO_ALERT"
        if max(a[1], b[1]) > 0.05 or min(a[2], b[2]) < 1e6:
            flag = "REMEASURE"
        flags[case] = (ratio, flag)
    return flags


def run(args, cwd, env):
    proc = subprocess.run(args, cwd=cwd, env=env, capture_output=True, timeout=120)
    if proc.returncode:
        raise RuntimeError((proc.stdout + proc.stderr).decode("utf8", "replace")[-2000:])
    return proc.stdout.decode("utf8").strip()


def collect(mode, label, out):
    rounds, warmups, batches = PROFILES[mode]
    require(not out.exists(), f"will not overwrite {out}")
    runs = []
    env = {k: v for k, v in os.environ.items()
           if not k.upper().startswith(("DOTNET_", "COMPLUS_", "CORECLR_"))}
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    with tempfile.TemporaryDirectory(prefix="novaclr-bench-") as tmp:
        wd = Path(tmp)
        for name in FILES:
            shutil.copyfile(PROJECT / name, wd / name)
        sdk = run(["dotnet", "--version"], wd, env)
        require(sdk.startswith("10."), "need SDK 10")
        run(BUILD, wd, env)
        dll = "bin/Release/net10.0/Reference.dll"
        report = dict(format=1, suite=SUITE, series_id=uuid.uuid4().hex,
                      created_utc=dt.datetime.now(dt.timezone.utc).isoformat(),
                      mode=mode, runtime="microsoft-dotnet", backend="jit-tiering-off",
                      sdk=sdk, os=platform.platform(), cpu=platform.processor() or platform.machine(),
                      logical_cpus=os.cpu_count(), host_label=label,
                      dll_sha256=digest((wd / dll).read_bytes()),
                      source_sha256=digest(b"\0".join((wd / f).read_bytes() for f in FILES)),
                      runner_sha256=digest(Path(__file__).read_bytes()), seed=SEED,
                      warmups=warmups, batches=batches, rounds=rounds,
                      build=" ".join(BUILD), launch=LAUNCH, processes=runs)
        for number, case in order(rounds):
            args = ["dotnet", dll, case, str(OPS[case]), str(SEED), str(warmups), str(batches)]
            result = json.loads(run(args, wd, env))
            runs.append(dict(round=number, run_id=uuid.uuid4().hex, case_id=case,
                             ops=OPS[case], **result))
    verify(report)
    out.parent.mkdir(exist_ok=True, parents=True)
    with out.open("x", encoding="utf8") as f:
        json.dump(report, f, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
        f.write("\n")
    return report


def load(path):
    return json.loads(Path(path).read_text(encoding="utf8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="cmd", required=True)
    for mode in PROFILES:
        cmd = commands.add_parser(mode)
        cmd.add_argument("--host", required=True, help="Stable anonymous machine + power profile")
        cmd.add_argument("--out", type=Path, required=True)
    commands.add_parser("verify").add_argument("file")
    cmp = commands.add_parser("compare")
    cmp.add_argument("before")
    cmp.add_argument("after")
    args = parser.parse_args()
    if args.cmd == "compare":
        flags = compare(load(args.before), load(args.after))
        for case, (ratio, flag) in flags.items():
            print(case, f"{ratio:.4f}x", flag)
        return 3 if any(f != "NO_ALERT" for _, f in flags.values()) else 0
    if args.cmd == "verify":
        show(load(args.file))
    else:
        show(collect(args.cmd, args.host, args.out))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print(f"Rejected: {str(exc)[:2000]}", file=sys.stderr)
        sys.exit(1)
