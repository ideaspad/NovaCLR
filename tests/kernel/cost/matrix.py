"""Cross-backend and cross-target Release benchmark matrix (Win-x64 + Wasm32).

python -B tests/kernel/cost/matrix.py collect --build X64_RELEASE_BUILD \\
    --sdk X64_RELEASE_SDK --wasm-sdk WASM32_RELEASE_SDK --packs EMSCRIPTEN_PACKS \\
    --dotnet DOTNET_EXE --host LAB --out NEW_DIR
python -B tests/kernel/cost/matrix.py verify NEW_DIR/matrix.json

Strictly additive over tests/kernel/cost/run.py (which stays 100% untouched).
Collects matched raw samples, recomputed median/p95/IQR/rel-MAD statistics,
process RSS / Wasm32 linear memory, and binary/gzip footprint across:
  - Win-x64 Release: Interp (BM-101..103 via cost/run.py), Static AOT (scalar +
    managed), and R9 seal_profile C1/C2 overhead vs ordinary framework seal.
  - Wasm32 Release (Node): Interp (BM-101 equivalent + startup) and Static AOT
    (scalar Clamp + Statics) plus libnovaclr.a / .wasm footprint.

Collection requires Windows x64 MSVC, .NET SDK 10.0.403 / 10.0.14, Emscripten
3.1.56 packs, and Node. Replay (verify) requires only Python 3.11+.
Does NOT approve production performance budgets or trigger a release.
"""
import argparse
from datetime import datetime, timezone
import gzip
import hashlib
import importlib.util
import json
import math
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


def _load_r1_cost():
    name = "_novaclr_cost_run"
    existing = sys.modules.get(name)
    if existing is not None:
        return existing
    spec = importlib.util.spec_from_file_location(name, HERE / "run.py")
    if spec is None or spec.loader is None:
        raise ImportError(f"cannot load {HERE / 'run.py'}")
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


r1_cost = _load_r1_cost()

SCHEMA = 1
SUITE = "novaclr-matrix-r9-v1"
CYCLES = 7
SEED = 37
CLAMP_CALLS = 65536
STATICS_CALLS = 16384
INTERIOR_WARMUP = 512
INTERIOR_SAMPLE = 4096

CLAMP_INPUTS = (-2**31, -1, 0, 1, 4, 10, 11, 2**31 - 1)
CLAMP_EMPTY_SUM = sum(CLAMP_INPUTS) * (CLAMP_CALLS // 8)
CLAMP_EXPECTED_SUM = sum(min(max(x, 0), 10) for x in CLAMP_INPUTS) * (CLAMP_CALLS // 8)
STATICS_WARMUP_SUM = sum(212 * i + 112 for i in range(STATICS_CALLS))
STATICS_SAMPLE_SUM = sum(212 * i + 112 for i in range(STATICS_CALLS, 2 * STATICS_CALLS))
INTERIOR_WARMUP_SUM = sum(CLAMP_INPUTS) * (INTERIOR_WARMUP // 8)
INTERIOR_SAMPLE_SUM = sum(CLAMP_INPUTS) * (INTERIOR_SAMPLE // 8)

MATRIX_PATHS = (
    "x64_aot_scalar_clamp",
    "x64_aot_scalar_statics",
    "x64_aot_managed_interior",
    "x64_r9_baseline_seal",
    "x64_r9_profile_c1",
    "x64_r9_profile_c2",
    "wasm32_interp_empty",
    "wasm32_interp_native",
    "wasm32_interp_clamp",
    "wasm32_startup_single",
    "wasm32_aot_scalar_clamp",
    "wasm32_aot_scalar_statics",
)

CELL_META = {
    "x64_aot_scalar_clamp": ("win-x64", "static_aot_scalar", True, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "x64_aot_scalar_statics": ("win-x64", "static_aot_scalar", True, STATICS_CALLS, STATICS_WARMUP_SUM, STATICS_SAMPLE_SUM, True),
    "x64_aot_managed_interior": ("win-x64", "static_aot_managed", True, INTERIOR_SAMPLE, INTERIOR_WARMUP_SUM, INTERIOR_SAMPLE_SUM, True),
    "x64_r9_baseline_seal": ("win-x64", "r9_baseline_seal", False, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "x64_r9_profile_c1": ("win-x64", "r9_profile_c1", False, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "x64_r9_profile_c2": ("win-x64", "r9_profile_c2", False, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "wasm32_interp_empty": ("wasm32", "control_empty", False, CLAMP_CALLS, CLAMP_EMPTY_SUM, CLAMP_EMPTY_SUM, False),
    "wasm32_interp_native": ("wasm32", "control_native_wasm", False, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "wasm32_interp_clamp": ("wasm32", "interp", False, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "wasm32_startup_single": ("wasm32", "interp_startup", False, 1, None, None, False),
    "wasm32_aot_scalar_clamp": ("wasm32", "static_aot_scalar", True, CLAMP_CALLS, CLAMP_EXPECTED_SUM, CLAMP_EXPECTED_SUM, False),
    "wasm32_aot_scalar_statics": ("wasm32", "static_aot_scalar", True, STATICS_CALLS, STATICS_WARMUP_SUM, STATICS_SAMPLE_SUM, True),
}

REQUIRED_ARTIFACTS = (
    "win_x64_novaclr_lib",
    "win_x64_ncr_aot_exe",
    "wasm32_libnovaclr_a",
    "wasm32_interp_wasm",
    "wasm32_aot_clamp_wasm",
    "wasm32_aot_statics_wasm",
    "api_h",
    "KernelCases.dll",
    "Probe.dll",
    "Work.dll",
)

DRIVERS = (
    "matrix.py",
    "matrix_x64_aot.cpp",
    "matrix_x64_r9.c",
    "matrix_wasm.c",
    "matrix_wasm_static.cpp",
    "matrix_wasm_runner.cjs",
)

UNMEASURED = [
    "disk cold start",
    "thermal and CPU frequency lock",
    "approved production application workload",
    "approved production performance budgets",
    "browser frame pacing",
]

FRAMEWORK_DLLS = (
    "System.Private.CoreLib.dll",
    "System.Runtime.dll",
    "System.Collections.dll",
)


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    return sha256_bytes(path.read_bytes())


def plan():
    rng = random.Random(SEED)
    for cycle in range(1, CYCLES + 1):
        paths = list(MATRIX_PATHS)
        rng.shuffle(paths)
        for path in paths:
            yield cycle, path


def percentile(values, q):
    ordered = sorted(float(v) for v in values)
    check(len(ordered) > 0, "empty sample set")
    if len(ordered) == 1:
        return ordered[0]
    pos = (len(ordered) - 1) * q
    lo = int(math.floor(pos))
    hi = int(math.ceil(pos))
    if lo == hi:
        return ordered[lo]
    return ordered[lo] + (ordered[hi] - ordered[lo]) * (pos - lo)


def compute_stats(values):
    ordered = sorted(float(v) for v in values)
    med = float(median(ordered))
    p25 = percentile(ordered, 0.25)
    p75 = percentile(ordered, 0.75)
    p95 = percentile(ordered, 0.95)
    mad = float(median([abs(x - med) for x in ordered]))
    rel_mad = (mad / med * 100.0) if med > 0.0 else 0.0
    return {
        "n": len(ordered),
        "median": round(med, 6),
        "p95": round(p95, 6),
        "iqr": round(p75 - p25, 6),
        "min": round(ordered[0], 6),
        "max": round(ordered[-1], 6),
        "rel_mad_pct": round(rel_mad, 6),
    }


def check_sample(path, sample):
    target, _backend, is_aot, sample_calls, warmup_sum, sample_sum, need_resumes = CELL_META[path]
    hz = sample["hz"]
    check(type(hz) is int and hz > 0, f"{path}: invalid clock frequency")
    if target == "win-x64":
        check(type(sample["peak_working_set_bytes"]) is int and sample["peak_working_set_bytes"] > 0,
              f"{path}: invalid peak_working_set_bytes")
        lc = sample["lifecycle_ticks"]
        check(isinstance(lc, dict) and {"seal", "close"} <= set(lc)
              and all(type(v) is int and v >= 0 for v in lc.values()),
              f"{path}: invalid lifecycle_ticks")
    else:
        check(type(sample["wasm_linear_memory_initial_bytes"]) is int and sample["wasm_linear_memory_initial_bytes"] > 0,
              f"{path}: invalid initial linear memory")
        check(type(sample["wasm_linear_memory_after_bytes"]) is int and
              sample["wasm_linear_memory_after_bytes"] >= sample["wasm_linear_memory_initial_bytes"],
              f"{path}: invalid final linear memory")
        check(type(sample["node_rss_bytes"]) is int and sample["node_rss_bytes"] > 0,
              f"{path}: invalid node_rss_bytes")

    if path == "wasm32_startup_single":
        check(sample["results"] == [4, 10], "wasm32_startup_single: wrong results")
        check(type(sample["startup_ticks"]) is int and sample["startup_ticks"] > 0,
              "wasm32_startup_single: invalid startup_ticks")
        return

    warmup_calls = INTERIOR_WARMUP if path == "x64_aot_managed_interior" else sample_calls
    for phase, expected_calls, expected_sum in (("warmup", warmup_calls, warmup_sum),
                                                ("sample", sample_calls, sample_sum)):
        batch = sample[phase]
        check(batch["calls"] == expected_calls, f"{path} {phase}: wrong call count")
        check(batch["sum"] == expected_sum, f"{path} {phase}: wrong checksum")
        check(type(batch["ticks"]) is int and batch["ticks"] > 0, f"{path} {phase}: non-positive ticks")
        if is_aot:
            entries = batch.get("compiled_entries")
            resumes = batch.get("compiled_resumes")
            check(type(entries) is int and entries == expected_calls,
                  f"{path} {phase}: static AOT cell did not execute compiled code ({entries} != {expected_calls})")
            check(type(resumes) is int and resumes >= 0, f"{path} {phase}: invalid compiled_resumes")
            if need_resumes:
                check(resumes > 0, f"{path} {phase}: expected compiled resumes > 0")


def build_summary(processes, r1_data):
    cells = {}
    for path in MATRIX_PATHS:
        target, backend, is_aot, sample_calls, _, _, _ = CELL_META[path]
        rows = [r["raw"] for r in processes if r["path"] == path]
        hz = rows[0]["hz"]
        if path == "wasm32_startup_single":
            us_vals = [r["startup_ticks"] * 1e6 / hz for r in rows]
            cell = {
                "target": target,
                "backend": backend,
                "metric": "us_per_startup",
                "stats": compute_stats(us_vals),
                "wasm_linear_memory_bytes": {
                    "initial": rows[0]["wasm_linear_memory_initial_bytes"],
                    "max_after": max(r["wasm_linear_memory_after_bytes"] for r in rows),
                },
                "node_rss_bytes": compute_stats([r["node_rss_bytes"] for r in rows]),
            }
        else:
            ns_vals = [r["sample"]["ticks"] * 1e9 / hz / sample_calls for r in rows]
            cell = {
                "target": target,
                "backend": backend,
                "metric": "ns_per_op",
                "ops_per_batch": sample_calls,
                "stats": compute_stats(ns_vals),
            }
            if is_aot:
                cell["compiled_entries_per_sample"] = rows[0]["sample"]["compiled_entries"]
                cell["compiled_resumes_per_sample"] = rows[0]["sample"]["compiled_resumes"]
            if target == "win-x64":
                cell["peak_working_set_bytes"] = compute_stats([r["peak_working_set_bytes"] for r in rows])
                cell["seal_us"] = compute_stats([r["lifecycle_ticks"]["seal"] * 1e6 / hz for r in rows])
                cell["close_us"] = compute_stats([r["lifecycle_ticks"]["close"] * 1e6 / hz for r in rows])
            else:
                cell["wasm_linear_memory_bytes"] = {
                    "initial": rows[0]["wasm_linear_memory_initial_bytes"],
                    "max_after": max(r["wasm_linear_memory_after_bytes"] for r in rows),
                }
                cell["node_rss_bytes"] = compute_stats([r["node_rss_bytes"] for r in rows])
        cells[path] = cell

    # Include recomputed R1 BM-101..103 summary anchored to the embedded r1_report.
    r1_rows = r1_data["processes"]
    r1_hz = r1_rows[0]["raw"]["hz"]
    r1_summary = {}
    for p in ("empty", "native", "interp"):
        vals = [r["raw"]["sample"]["ticks"] * 1e9 / r1_hz / 65536 for r in r1_rows if r["path"] == p]
        r1_summary[f"bm101_{p}_ns_per_op"] = compute_stats(vals)
    for p in ("single", "pair"):
        vals = [r["raw"]["ticks"]["total"] * 1e6 / r1_hz for r in r1_rows if r["path"] == p]
        peaks = [r["raw"]["peak_working_set_bytes"] for r in r1_rows if r["path"] == p]
        r1_summary[f"bm102_{p}_total_us"] = compute_stats(vals)
        r1_summary[f"bm102_{p}_peak_working_set_bytes"] = compute_stats(peaks)
    for p in ("short", "dense"):
        vals = [r["raw"]["ticks"]["first"] * 1e6 / r1_hz / 128 for r in r1_rows if r["path"] == p]
        r1_summary[f"bm103_{p}_first_us_per_method"] = compute_stats(vals)

    base_ns = cells["x64_r9_baseline_seal"]["stats"]["median"]
    ratios = {
        "x64_aot_vs_interp_clamp": round(
            cells["x64_aot_scalar_clamp"]["stats"]["median"] / r1_summary["bm101_interp_ns_per_op"]["median"], 6
        ),
        "wasm32_aot_vs_interp_clamp": round(
            cells["wasm32_aot_scalar_clamp"]["stats"]["median"] / cells["wasm32_interp_clamp"]["stats"]["median"], 6
        ),
        "x64_r9_c1_vs_baseline_clamp": round(cells["x64_r9_profile_c1"]["stats"]["median"] / base_ns, 6),
        "x64_r9_c2_vs_baseline_clamp": round(cells["x64_r9_profile_c2"]["stats"]["median"] / base_ns, 6),
    }
    return {"cells": cells, "r1_interp": r1_summary, "ratios": ratios}


def verify(data):
    check(type(data["schema"]) is int and data["schema"] == SCHEMA, "wrong matrix schema")
    check(data["suite"] == SUITE, "wrong matrix suite")
    check(data["configuration"] == "Release", "matrix requires Release configuration")
    check(data["budgets_approved"] is False, "matrix cannot certify approved production budgets")
    check(data["unmeasured"] == UNMEASURED, "modified unmeasured scope")
    check(re.fullmatch(r"[A-Za-z0-9_-]{1,32}", data["host"]), "invalid host label")
    check(isinstance(data["revision"], str) and data["revision"], "missing revision")

    artifacts = data["artifacts"]
    check(set(artifacts) >= set(REQUIRED_ARTIFACTS), "missing required artifacts")
    for name in REQUIRED_ARTIFACTS:
        rec = artifacts[name]
        check(type(rec["bytes"]) is int and rec["bytes"] > 0, f"invalid byte size for {name}")
        check(re.fullmatch(r"[0-9a-f]{64}", rec["sha256"]), f"invalid sha256 for {name}")
        if name.endswith("_wasm"):
            check(type(rec.get("gzip_bytes")) is int and 0 < rec["gzip_bytes"] <= rec["bytes"],
                  f"invalid gzip_bytes for {name}")
    for dll, pinned in r1_cost.INPUTS.items():
        check(artifacts[dll]["sha256"] == pinned, f"pinned fixture hash mismatch: {dll}")

    drivers = data["drivers"]
    check(set(drivers) == set(DRIVERS) and
          all(re.fullmatch(r"[0-9a-f]{64}", h) for h in drivers.values()), "driver inventory mismatch")

    r1_data = data["r1_report"]
    r1_cost.verify(r1_data)
    check(r1_data["sha256"]["novaclr.lib"] == artifacts["win_x64_novaclr_lib"]["sha256"],
          "r1_report novaclr.lib does not match matrix artifact")
    check(r1_data["sha256"]["api.h"] == artifacts["api_h"]["sha256"],
          "r1_report api.h does not match matrix artifact")

    runs = data["processes"]
    expected_plan = list(plan())
    check(len(runs) == len(expected_plan), "process count mismatch")
    check(len({r["run_id"] for r in runs}) == len(runs), "duplicate run_id")
    x64_hz = None
    wasm_hz = None
    for row, (cycle, path) in zip(runs, expected_plan, strict=True):
        check((row["cycle"], row["path"]) == (cycle, path), "run order or path mismatch")
        check(re.fullmatch(r"[0-9a-f]{32}", row["run_id"]), "invalid run_id")
        check_sample(path, row["raw"])
        hz = row["raw"]["hz"]
        if CELL_META[path][0] == "win-x64":
            if x64_hz is None:
                x64_hz = hz
            check(hz == x64_hz, "inconsistent win-x64 QPC frequency")
        else:
            check(hz == 1_000_000_000, "unexpected wasm32 clock frequency")
            if wasm_hz is None:
                wasm_hz = hz
            check(hz == wasm_hz, "inconsistent wasm32 clock frequency")

    expected_summary = build_summary(runs, r1_data)
    check(data["summary"] == expected_summary, "summary does not match recomputed raw statistics")
    return expected_summary


def controls(data):
    """In-memory mutation controls verifying rejection without modifying raw data."""
    by_path = {r["path"]: r["raw"] for r in data["processes"]}
    cases = [
        (data, "schema", 99),
        (data, "suite", "wrong"),
        (data, "configuration", "Debug"),
        (data, "budgets_approved", True),
        (data["artifacts"]["win_x64_novaclr_lib"], "sha256", "0" * 64),
        (data["artifacts"]["wasm32_interp_wasm"], "gzip_bytes", 0),
        (by_path["x64_aot_scalar_clamp"]["sample"], "sum", -1),
        (by_path["x64_aot_scalar_clamp"]["sample"], "compiled_entries", 0),
        (by_path["x64_aot_scalar_statics"]["sample"], "compiled_resumes", 0),
        (by_path["x64_aot_managed_interior"]["sample"], "compiled_entries", 0),
        (by_path["x64_r9_profile_c1"]["sample"], "ticks", 0),
        (by_path["x64_r9_profile_c2"], "peak_working_set_bytes", 0),
        (by_path["wasm32_interp_clamp"]["sample"], "calls", 1),
        (by_path["wasm32_aot_scalar_clamp"]["sample"], "compiled_entries", 0),
        (by_path["wasm32_startup_single"], "results", [4, 9]),
        (data["summary"]["cells"]["x64_aot_scalar_clamp"]["stats"], "median", -1.0),
    ]
    for record, key, bad in cases:
        original = record[key]
        record[key] = bad
        try:
            verify(data)
        except ValueError:
            continue
        finally:
            record[key] = original
        raise ValueError(f"accepted modified {key}")
    print(f"matrix replay and {len(cases)} rejection checks OK")


def print_summary(data):
    s = data["summary"]
    print(f"{SUITE} ({data['host']}) — diagnostic only, budgets_approved=False")
    r1 = s["r1_interp"]
    print(f"  win-x64 interp BM-101 clamp: median={r1['bm101_interp_ns_per_op']['median']:.3f} ns/op "
          f"(p95={r1['bm101_interp_ns_per_op']['p95']:.3f}, iqr={r1['bm101_interp_ns_per_op']['iqr']:.3f})")
    for path in MATRIX_PATHS:
        c = s["cells"][path]
        st = c["stats"]
        extra = ""
        if "peak_working_set_bytes" in c:
            extra = f", rss_max={int(c['peak_working_set_bytes']['max'])} B"
        elif "wasm_linear_memory_bytes" in c:
            extra = (f", wasm_mem={c['wasm_linear_memory_bytes']['max_after']} B, "
                     f"node_rss_max={int(c['node_rss_bytes']['max'])} B")
        print(f"  {path:28s}: median={st['median']:.3f} {c['metric']} "
              f"(p95={st['p95']:.3f}, iqr={st['iqr']:.3f}{extra})")
    a = data["artifacts"]
    print(f"  footprints: novaclr.lib={a['win_x64_novaclr_lib']['bytes']} B, "
          f"ncr_aot.exe={a['win_x64_ncr_aot_exe']['bytes']} B, "
          f"libnovaclr.a={a['wasm32_libnovaclr_a']['bytes']} B, "
          f"interp.wasm={a['wasm32_interp_wasm']['bytes']} B (gz {a['wasm32_interp_wasm']['gzip_bytes']} B), "
          f"aot_clamp.wasm={a['wasm32_aot_clamp_wasm']['bytes']} B (gz {a['wasm32_aot_clamp_wasm']['gzip_bytes']} B)")


def _run_cmd(work, label, cmd, env=None, timeout=300):
    with (work / f"{label}.log").open("wb") as log:
        proc = subprocess.run(list(map(str, cmd)), cwd=work, env=env, stdout=log,
                              stderr=subprocess.STDOUT, timeout=timeout, check=False)
    if proc.returncode != 0:
        tail = (work / f"{label}.log").read_text(encoding="utf-8", errors="replace")[-2500:]
        raise RuntimeError(f"{label} failed (rc={proc.returncode}):\n{tail}")


def _emscripten_env(packs, pack_version, node, work):
    def tools(kind):
        return packs / f"Microsoft.NET.Runtime.Emscripten.3.1.56.{kind}.win-x64" / pack_version / "tools"
    sdk = tools("Sdk")
    em = sdk / "emscripten"
    python = tools("Python") / "python.exe"
    cache = tools("Cache") / "emscripten/cache"
    for item in (python, em / "emcc.py", em / "em++.py", cache / "sysroot"):
        check(item.exists(), f"missing Emscripten component: {item}")
    env = os.environ.copy()
    env.update(
        EM_CACHE=str(cache),
        EM_CONFIG=str(em / ".emscripten"),
        DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
        DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
        DOTNET_EMSCRIPTEN_NODE_JS=str(node),
        EMSDK_PYTHON=str(python),
        PYTHONDONTWRITEBYTECODE="1",
        TEMP=str(work),
        TMP=str(work),
    )
    return env, em, python


def _artifact_record(path, include_gzip=False):
    raw = path.read_bytes()
    rec = {"bytes": len(raw), "sha256": sha256_bytes(raw)}
    if include_gzip:
        rec["gzip_bytes"] = len(gzip.compress(raw, compresslevel=9, mtime=0))
    return rec


def collect(args):
    check(os.name == "nt" and platform.machine().lower() in ("amd64", "x86_64") and
          os.environ.get("VSCMD_ARG_TGT_ARCH") == "x64", "requires Windows x64 MSVC environment")
    check(re.fullmatch(r"[A-Za-z0-9_-]{1,32}", args.host), "use a short anonymous host label")
    work = args.out.resolve()
    check(not work.is_relative_to(ROOT), "choose a new output directory outside the repository")
    work.mkdir(parents=True, exist_ok=False)

    build_dir = args.build.resolve()
    x64_sdk = args.sdk.resolve()
    wasm_sdk = args.wasm_sdk.resolve()
    packs = args.packs.resolve()
    dotnet = Path(shutil.which(args.dotnet) or args.dotnet).resolve()
    node = Path(shutil.which(args.node) or args.node).resolve()
    cl = Path(shutil.which("cl.exe") or "missing")
    check(cl.is_file() and dotnet.is_file() and node.is_file(), "need MSVC cl.exe, dotnet, and node")

    x64_lib = x64_sdk / "lib/novaclr.lib"
    x64_api = x64_sdk / "include/novaclr/api.h"
    aot_tool = x64_sdk / "bin/ncr_aot.exe"
    aot_share = x64_sdk / "share/novaclr"
    wasm_lib = wasm_sdk / "lib/libnovaclr.a"
    wasm_api = wasm_sdk / "include/novaclr/api.h"
    for req in (x64_lib, x64_api, aot_tool, aot_share / "aot/static_package.h",
                aot_share / "aot/mixed.h", wasm_lib, wasm_api):
        check(req.is_file(), f"missing SDK artifact: {req}")
    check(sha256_file(x64_api) == sha256_file(wasm_api), "x64 and wasm32 api.h differ")
    check(sha256_file(x64_lib) == sha256_file(build_dir / "novaclr.lib"),
          "sdk novaclr.lib differs from build novaclr.lib")

    fx = dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
    for dll in FRAMEWORK_DLLS:
        check((fx / dll).is_file(), f"missing framework assembly: {fx / dll}")

    # 1. Collect or verify embedded R1 BM-101..103 report (keeping cost/run.py untouched).
    r1_dir = work / "r1"
    if args.r1_report:
        r1_report_path = args.r1_report.resolve()
        r1_data = json.loads(r1_report_path.read_bytes())
        r1_cost.verify(r1_data)
        check(r1_data["sha256"]["novaclr.lib"] == sha256_file(x64_lib),
              "supplied --r1-report novaclr.lib does not match --sdk")
        cases_dll = r1_report_path.parent / "KernelCases.dll"
        probe_dll = r1_report_path.parent / "Probe.dll"
        work_dll = r1_report_path.parent / "Work.dll"
        r1_dir.mkdir()
        for src_p, dst_n in ((cases_dll, "KernelCases.dll"), (probe_dll, "Probe.dll"), (work_dll, "Work.dll")):
            shutil.copyfile(src_p, r1_dir / dst_n)
    else:
        r1_args = argparse.Namespace(build=build_dir, out=r1_dir, host=args.host, dotnet=str(dotnet))
        r1_report_path = r1_cost.collect(r1_args)
        r1_data = json.loads(r1_report_path.read_bytes())
        r1_cost.verify(r1_data)

    cases_dll = r1_dir / "KernelCases.dll"
    probe_dll = r1_dir / "Probe.dll"
    work_dll = r1_dir / "Work.dll"

    # 2. Build Win-x64 Static AOT benchmark executables (scalar Clamp, scalar Statics, managed Interior).
    aot_dir = work / "x64-aot"
    aot_dir.mkdir()
    x64_aot_specs = [
        ("clamp", 1, 9101, ["scalar", "all", "Probe", "Clamp", "i32(i32,i32)", probe_dll]),
        ("statics", 2, 9102, ["scalar", "root", "Nova.Tests.KernelCases", "Statics", "i32(i32)", cases_dll]),
        ("interior", 3, 9103, ["managed", "root", "Nova.Tests.KernelCases", "Interior", "i32(i32)", cases_dll,
                               "--framework", *(fx / d for d in FRAMEWORK_DLLS)]),
    ]
    x64_aot_exes = {}
    for stem, kind, pkg_id, spec_args in x64_aot_specs:
        sub = aot_dir / stem
        sub.mkdir()
        _run_cmd(sub, f"aot-gen-{stem}", [aot_tool, "--target", "win-x64", "generated.cpp", str(pkg_id), *spec_args])
        exe = sub / f"aot_{stem}.exe"
        _run_cmd(sub, f"aot-build-{stem}", [
            cl, *r1_cost.FLAGS, "/std:c++17", "/EHsc",
            f"/DCELL_KIND={kind}", f"/DPACKAGE_ID={pkg_id}u",
            f"/I{x64_sdk / 'include'}", f"/I{aot_share}", f"/I{sub}",
            HERE / "matrix_x64_aot.cpp", f"/Fe:{exe}",
            "/link", x64_lib, "psapi.lib", "bcrypt.lib",
        ])
        x64_aot_exes[stem] = exe

    # 3. Build Win-x64 pure-C11 R9 seal_profile benchmark executable.
    r9_dir = work / "x64-r9"
    r9_dir.mkdir()
    r9_exe = r9_dir / "bench_r9.exe"
    _run_cmd(r9_dir, "r9-build", [
        cl, *r1_cost.FLAGS, "/TC", "/std:c11",
        f"/I{x64_sdk / 'include'}", HERE / "matrix_x64_r9.c", f"/Fe:{r9_exe}",
        "/link", x64_lib, "psapi.lib", "bcrypt.lib",
    ])

    # 4. Build Wasm32 Release benchmarks (interp + static AOT Clamp + static AOT Statics).
    wasm_dir = work / "wasm32"
    wasm_dir.mkdir()
    em_env, em, em_py = _emscripten_env(packs, args.pack_version, node, wasm_dir)
    base_exports = [
        "_malloc", "_free", "_bench_init", "_bench_clamp_batch", "_bench_statics_batch",
        "_bench_startup_once", "_bench_last_sum_lo", "_bench_last_sum_hi", "_bench_close",
    ]
    _run_cmd(wasm_dir, "wasm-interp-cc", [
        em_py, "-B", em / "emcc.py", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
        "-I", wasm_sdk / "include", "-c", HERE / "matrix_wasm.c", "-o", wasm_dir / "interp.o",
    ], env=em_env)
    wasm_interp_js = wasm_dir / "interp.js"
    _run_cmd(wasm_dir, "wasm-interp-link", [
        em_py, "-B", em / "em++.py", "-O2", "-std=c++17", "-fwasm-exceptions",
        wasm_dir / "interp.o", wasm_lib,
        "-sMODULARIZE=1", "-sEXPORT_NAME=createBench", "-sALLOW_MEMORY_GROWTH=1",
        "-sEXPORTED_FUNCTIONS=" + ",".join(base_exports), "--no-entry",
        "-o", wasm_interp_js,
    ], env=em_env)

    wasm_aot_js = {}
    wasm_aot_specs = [
        ("clamp", 9201, ["scalar", "all", "Probe", "Clamp", "i32(i32,i32)", probe_dll]),
        ("statics", 9202, ["scalar", "root", "Nova.Tests.KernelCases", "Statics", "i32(i32)", cases_dll]),
    ]
    aot_exports = [*base_exports, "_bench_static_entries", "_bench_static_resumes"]
    for stem, pkg_id, spec_args in wasm_aot_specs:
        sub = wasm_dir / f"aot-{stem}"
        sub.mkdir()
        _run_cmd(sub, f"wasm-aot-gen-{stem}", [aot_tool, "--target", "wasm32", "generated.cpp", str(pkg_id), *spec_args])
        _run_cmd(sub, f"wasm-aot-cc-{stem}", [
            em_py, "-B", em / "emcc.py", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
            "-DNCR_BENCH_STATIC", f"-DPACKAGE_ID={pkg_id}u",
            "-I", wasm_sdk / "include", "-c", HERE / "matrix_wasm.c", "-o", sub / "driver.o",
        ], env=em_env)
        _run_cmd(sub, f"wasm-aot-prov-{stem}", [
            em_py, "-B", em / "em++.py", "-std=c++17", "-fwasm-exceptions", "-O2",
            "-Wall", "-Wextra", "-Werror", "-I", aot_share, "-I", sub,
            "-c", HERE / "matrix_wasm_static.cpp", "-o", sub / "provider.o",
        ], env=em_env)
        mod_js = sub / f"aot_{stem}.js"
        _run_cmd(sub, f"wasm-aot-link-{stem}", [
            em_py, "-B", em / "em++.py", "-O2", "-std=c++17", "-fwasm-exceptions",
            sub / "provider.o", sub / "driver.o", wasm_lib,
            "-sMODULARIZE=1", "-sEXPORT_NAME=createBench", "-sALLOW_MEMORY_GROWTH=1",
            "-sEXPORTED_FUNCTIONS=" + ",".join(aot_exports), "--no-entry",
            "-o", mod_js,
        ], env=em_env)
        wasm_aot_js[stem] = mod_js

    # 5. Execute randomized fresh-process benchmark schedule (seed 37, 7 cycles x 12 paths).
    raw_dir = work / "samples"
    raw_dir.mkdir()
    runner_js = HERE / "matrix_wasm_runner.cjs"
    fx_args = [str(fx / d) for d in FRAMEWORK_DLLS]
    processes = []
    for cycle, path in plan():
        if path == "x64_aot_scalar_clamp":
            cmd = [x64_aot_exes["clamp"], probe_dll]
        elif path == "x64_aot_scalar_statics":
            cmd = [x64_aot_exes["statics"], cases_dll]
        elif path == "x64_aot_managed_interior":
            cmd = [x64_aot_exes["interior"], cases_dll, *fx_args]
        elif path == "x64_r9_baseline_seal":
            cmd = [r9_exe, "baseline", cases_dll, *fx_args]
        elif path == "x64_r9_profile_c1":
            cmd = [r9_exe, "c1", cases_dll, *fx_args]
        elif path == "x64_r9_profile_c2":
            cmd = [r9_exe, "c2", cases_dll, *fx_args]
        elif path == "wasm32_interp_empty":
            cmd = [node, runner_js, wasm_interp_js, "wasm_interp_empty", probe_dll]
        elif path == "wasm32_interp_native":
            cmd = [node, runner_js, wasm_interp_js, "wasm_interp_native", probe_dll]
        elif path == "wasm32_interp_clamp":
            cmd = [node, runner_js, wasm_interp_js, "wasm_interp_clamp", probe_dll]
        elif path == "wasm32_startup_single":
            cmd = [node, runner_js, wasm_interp_js, "wasm_startup_single", cases_dll]
        elif path == "wasm32_aot_scalar_clamp":
            cmd = [node, runner_js, wasm_aot_js["clamp"], "wasm_aot_clamp", probe_dll]
        elif path == "wasm32_aot_scalar_statics":
            cmd = [node, runner_js, wasm_aot_js["statics"], "wasm_aot_statics", cases_dll]
        else:
            raise ValueError(f"unhandled path: {path}")
        out_file = raw_dir / f"{cycle:02d}-{path}.json"
        err_file = raw_dir / f"{cycle:02d}-{path}.err"
        with out_file.open("xb") as out_s, err_file.open("xb") as err_s:
            proc = subprocess.run(list(map(str, cmd)), cwd=work, stdout=out_s, stderr=err_s, timeout=120, check=False)
        if proc.returncode != 0:
            raise RuntimeError(f"sample {cycle:02d}-{path} failed (rc={proc.returncode}): "
                               f"{err_file.read_text(encoding='utf-8', errors='replace')[-1000:]}")
        sample = json.loads(out_file.read_bytes())
        check_sample(path, sample)
        processes.append({"cycle": cycle, "path": path, "run_id": uuid.uuid4().hex, "raw": sample})

    artifacts = {
        "win_x64_novaclr_lib": _artifact_record(x64_lib),
        "win_x64_ncr_aot_exe": _artifact_record(aot_tool),
        "wasm32_libnovaclr_a": _artifact_record(wasm_lib),
        "wasm32_interp_wasm": _artifact_record(wasm_dir / "interp.wasm", include_gzip=True),
        "wasm32_aot_clamp_wasm": _artifact_record(wasm_dir / "aot-clamp/aot_clamp.wasm", include_gzip=True),
        "wasm32_aot_statics_wasm": _artifact_record(wasm_dir / "aot-statics/aot_statics.wasm", include_gzip=True),
        "api_h": _artifact_record(x64_api),
        "KernelCases.dll": _artifact_record(cases_dll),
        "Probe.dll": _artifact_record(probe_dll),
        "Work.dll": _artifact_record(work_dll),
    }
    drivers = {name: sha256_file(HERE / name) for name in DRIVERS}
    data = {
        "schema": SCHEMA,
        "suite": SUITE,
        "configuration": "Release",
        "budgets_approved": False,
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "host": args.host,
        "revision": r1_cost.revision(),
        "windows": platform.version(),
        "cpu": platform.processor(),
        "msvc": os.getenv("VCToolsVersion"),
        "node": subprocess.check_output([str(node), "--version"], text=True, timeout=30).strip(),
        "unmeasured": UNMEASURED,
        "artifacts": artifacts,
        "drivers": drivers,
        "r1_report": r1_data,
        "processes": processes,
        "summary": build_summary(processes, r1_data),
    }
    verify(data)
    report = work / "matrix.json"
    with report.open("x", encoding="utf-8") as stream:
        json.dump(data, stream, indent=2, sort_keys=True)
        stream.write("\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="mode", required=True)
    gather = sub.add_parser("collect")
    gather.add_argument("--build", type=Path, required=True)
    gather.add_argument("--sdk", type=Path, required=True)
    gather.add_argument("--wasm-sdk", type=Path, required=True)
    gather.add_argument("--packs", type=Path, required=True)
    gather.add_argument("--pack-version", default="10.0.16")
    gather.add_argument("--out", type=Path, required=True)
    gather.add_argument("--host", required=True)
    gather.add_argument("--dotnet", default="dotnet")
    gather.add_argument("--node", default="node")
    gather.add_argument("--r1-report", type=Path, help="Optional pre-verified cost/run.py report.json from the same SDK")
    sub.add_parser("verify").add_argument("report", type=Path)
    args = parser.parse_args()
    report = collect(args) if args.mode == "collect" else args.report
    data = json.loads(report.read_bytes())
    verify(data)
    controls(data)
    print_summary(data)


if __name__ == "__main__":
    try:
        main()
    except (KeyError, TypeError, OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        sys.exit(f"Cross-target matrix benchmark failed: {exc}")
