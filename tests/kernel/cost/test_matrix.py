"""Offline unit and negative-control tests for tests/kernel/cost/matrix.py."""
import copy
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import matrix  # noqa: E402
r1_cost = matrix.r1_cost


def _synthetic_r1_report(lib_sha, api_sha):
    hz = 10_000_000
    hashes = {name: "a" * 64 for name in r1_cost.FILES}
    hashes.update(r1_cost.INPUTS)
    hashes["Work.cs"] = hashlib.sha256(r1_cost.corpus().encode()).hexdigest()
    hashes["novaclr.lib"] = lib_sha
    hashes["api.h"] = api_sha

    def make_methods(dense):
        offsets = ([14 * j + k for j in range(8) for k in (0, 1, 6, 8, 13)] + [112, 117]
                   if dense else [0, 1, 6, 7])
        blocks = 17 if dense else 1
        n = len(offsets)
        rows = []
        for i in range(128):
            result = 2000 + i * (10 if dense else 1) + i % 9
            steps = 3 * min(i % 9 + 1, 8) + 2 if dense else 4
            rows.append({
                "name": ("Dense" if dense else "Short") + str(i),
                "values": [result] * 3,
                "il_offsets": offsets,
                "blocks": blocks,
                "il_bytes": offsets[-1] + 1,
                "steps": steps,
                "ir_bytes": n * 20 + blocks * 12,
                "code_bytes": n * 8,
                "side_bytes": n * 4,
                "capacity_bytes": n * 16,
                "verify_ns": 100,
                "encode_ns": 50,
                "execute_ns": 25,
            })
        return rows

    procs = []
    for idx, (cycle, path) in enumerate(r1_cost.plan()):
        if path in ("empty", "native", "interp"):
            expected = matrix.CLAMP_EMPTY_SUM if path == "empty" else matrix.CLAMP_EXPECTED_SUM
            ticks = 5000 if path == "empty" else 9000 if path == "native" else 70000
            raw = {
                "hz": hz,
                "warmup": {"calls": 65536, "ticks": ticks + cycle, "sum": expected},
                "sample": {"calls": 65536, "ticks": ticks + cycle * 10, "sum": expected},
            }
        elif path in ("single", "pair"):
            parts = {"create": 10, "load": 400, "release_input": 2, "seal": 50,
                     "resolve": 40, "first": 80, "second": 5}
            parts["total"] = sum(parts.values())
            raw = {"hz": hz, "peak_working_set_bytes": 4_000_000, "results": [4, 10], "ticks": parts}
        else:
            raw = {
                "hz": hz,
                "peak_working_set_bytes": 5_000_000,
                "stable_handles": 128,
                "budget": 64,
                "ticks": {k: 1000 + i for i, k in enumerate(r1_cost.WORK)},
                "methods": make_methods(path == "dense"),
            }
        procs.append({"cycle": cycle, "path": path, "run_id": f"{idx + 1:032x}", "raw": raw})

    return {
        "suite": r1_cost.SUITE,
        "backend": "novaclr-slot-interpreter",
        "configuration": "Release",
        "created_utc": "2026-12-31T00:00:00+00:00",
        "host": "unit-lab",
        "revision": "synthetic",
        "driver_flags": r1_cost.FLAGS,
        "clock": "QPC",
        "cache": "fresh process, disk uncontrolled",
        "unmeasured": r1_cost.NOT_MEASURED,
        "sha256": hashes,
        "processes": procs,
    }


def make_synthetic_matrix(lib_sha="1" * 64, api_sha="2" * 64, tool_sha="3" * 64):
    r1_data = _synthetic_r1_report(lib_sha, api_sha)
    processes = []
    for idx, (cycle, path) in enumerate(matrix.plan()):
        target, _backend, is_aot, calls, w_sum, s_sum, need_resumes = matrix.CELL_META[path]
        if target == "win-x64":
            hz = 10_000_000
            warmup_calls = matrix.INTERIOR_WARMUP if path == "x64_aot_managed_interior" else calls
            w_rec = {"calls": warmup_calls, "ticks": 10000 + cycle * 17, "sum": w_sum}
            s_rec = {"calls": calls, "ticks": 12000 + cycle * 31, "sum": s_sum}
            if is_aot:
                w_rec["compiled_entries"] = warmup_calls
                w_rec["compiled_resumes"] = warmup_calls * 3 if need_resumes else 0
                s_rec["compiled_entries"] = calls
                s_rec["compiled_resumes"] = calls * 3 if need_resumes else 0
            raw = {
                "hz": hz,
                "peak_working_set_bytes": 4_200_000 + cycle * 4096,
                "lifecycle_ticks": {"create": 10, "load": 200, "seal": 150, "resolve": 50, "close": 40},
                "warmup": w_rec,
                "sample": s_rec,
            }
        else:
            hz = 1_000_000_000
            raw = {
                "hz": hz,
                "wasm_linear_memory_initial_bytes": 16_777_216,
                "wasm_linear_memory_after_bytes": 16_777_216,
                "node_rss_bytes": 48_000_000 + cycle * 4096,
            }
            if path == "wasm32_startup_single":
                raw["startup_ticks"] = 500_000 + cycle * 1000
                raw["results"] = [4, 10]
            else:
                w_rec = {"calls": calls, "ticks": 2_000_000 + cycle * 1000, "sum": w_sum}
                s_rec = {"calls": calls, "ticks": 2_100_000 + cycle * 2000, "sum": s_sum}
                if is_aot:
                    w_rec["compiled_entries"] = calls
                    w_rec["compiled_resumes"] = calls * 3 if need_resumes else 0
                    s_rec["compiled_entries"] = calls
                    s_rec["compiled_resumes"] = calls * 3 if need_resumes else 0
                raw["warmup"] = w_rec
                raw["sample"] = s_rec
        processes.append({"cycle": cycle, "path": path, "run_id": f"{idx + 1000:032x}", "raw": raw})

    artifacts = {
        "win_x64_novaclr_lib": {"bytes": 24_000_000, "sha256": lib_sha},
        "win_x64_ncr_aot_exe": {"bytes": 2_100_000, "sha256": tool_sha},
        "wasm32_libnovaclr_a": {"bytes": 6_500_000, "sha256": "4" * 64},
        "wasm32_interp_wasm": {"bytes": 900_000, "gzip_bytes": 320_000, "sha256": "5" * 64},
        "wasm32_aot_clamp_wasm": {"bytes": 905_000, "gzip_bytes": 322_000, "sha256": "6" * 64},
        "wasm32_aot_statics_wasm": {"bytes": 906_000, "gzip_bytes": 323_000, "sha256": "7" * 64},
        "api_h": {"bytes": 16_164, "sha256": api_sha},
        "KernelCases.dll": {"bytes": 4608, "sha256": r1_cost.INPUTS["KernelCases.dll"]},
        "Probe.dll": {"bytes": 4096, "sha256": r1_cost.INPUTS["Probe.dll"]},
        "Work.dll": {"bytes": 12000, "sha256": r1_cost.INPUTS["Work.dll"]},
    }
    data = {
        "schema": matrix.SCHEMA,
        "suite": matrix.SUITE,
        "configuration": "Release",
        "budgets_approved": False,
        "created_utc": "2026-12-31T00:00:00+00:00",
        "host": "unit-lab",
        "revision": "synthetic",
        "unmeasured": matrix.UNMEASURED,
        "artifacts": artifacts,
        "drivers": {name: "b" * 64 for name in matrix.DRIVERS},
        "r1_report": r1_data,
        "processes": processes,
        "summary": matrix.build_summary(processes, r1_data),
    }
    return data


class MatrixBenchmarkTests(unittest.TestCase):
    def test_statistics_formulas(self):
        stats = matrix.compute_stats([10.0, 20.0, 30.0, 40.0, 50.0])
        self.assertEqual(stats["n"], 5)
        self.assertEqual(stats["median"], 30.0)
        self.assertEqual(stats["iqr"], 20.0)
        self.assertEqual(stats["p95"], 48.0)
        self.assertEqual(stats["min"], 10.0)
        self.assertEqual(stats["max"], 50.0)
        self.assertAlmostEqual(stats["rel_mad_pct"], 33.333333, places=5)

    def test_verify_and_built_in_controls(self):
        data = make_synthetic_matrix()
        summary = matrix.verify(data)
        self.assertEqual(set(summary["cells"]), set(matrix.MATRIX_PATHS))
        self.assertIn("x64_aot_vs_interp_clamp", summary["ratios"])
        self.assertIn("wasm32_aot_vs_interp_clamp", summary["ratios"])
        self.assertIn("x64_r9_c1_vs_baseline_clamp", summary["ratios"])
        self.assertIn("x64_r9_c2_vs_baseline_clamp", summary["ratios"])
        matrix.controls(data)

    def test_structural_negative_controls(self):
        base = make_synthetic_matrix()

        # 1. Duplicate run_id rejected.
        dup = copy.deepcopy(base)
        dup["processes"][1]["run_id"] = dup["processes"][0]["run_id"]
        with self.assertRaisesRegex(ValueError, "duplicate run_id"):
            matrix.verify(dup)

        # 2. Missing process row / cell rejected.
        short = copy.deepcopy(base)
        short["processes"].pop()
        with self.assertRaisesRegex(ValueError, "process count"):
            matrix.verify(short)

        # 3. Altered seed-37 schedule order rejected.
        swapped = copy.deepcopy(base)
        swapped["processes"][0], swapped["processes"][1] = swapped["processes"][1], swapped["processes"][0]
        with self.assertRaisesRegex(ValueError, "run order"):
            matrix.verify(swapped)

        # 4. Cross-report library mismatch between r1_report and matrix artifacts rejected.
        mismatch = copy.deepcopy(base)
        mismatch["r1_report"]["sha256"]["novaclr.lib"] = "f" * 64
        with self.assertRaisesRegex(ValueError, "r1_report novaclr.lib"):
            matrix.verify(mismatch)

        # 5. Precomputed p95/IQR drift rejected.
        drift = copy.deepcopy(base)
        drift["summary"]["cells"]["wasm32_interp_clamp"]["stats"]["p95"] += 1.0
        with self.assertRaisesRegex(ValueError, "recomputed"):
            matrix.verify(drift)

        # 6. Boolean schema (True == 1) rejected.
        bool_schema = copy.deepcopy(base)
        bool_schema["schema"] = True
        with self.assertRaisesRegex(ValueError, "wrong matrix schema"):
            matrix.verify(bool_schema)

        # 7. Missing required lifecycle_ticks keys ("seal"/"close") rejected.
        for missing_key in ("seal", "close"):
            bad_lc = copy.deepcopy(base)
            x64_row = next(r for r in bad_lc["processes"] if r["path"] == "x64_aot_scalar_clamp")
            del x64_row["raw"]["lifecycle_ticks"][missing_key]
            with self.assertRaisesRegex(ValueError, "invalid lifecycle_ticks"):
                matrix.verify(bad_lc)

        # 8. Inconsistent / non-nanosecond wasm32 clock frequency rejected.
        bad_wasm_hz = copy.deepcopy(base)
        wasm_row = next(r for r in bad_wasm_hz["processes"] if r["path"] == "wasm32_interp_clamp")
        wasm_row["raw"]["hz"] = 2_000_000_000
        with self.assertRaisesRegex(ValueError, "wasm32 clock frequency"):
            matrix.verify(bad_wasm_hz)

        # 9. CLI verify round-trip works offline on matrix.json.
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "matrix.json"
            path.write_text(json.dumps(base), encoding="utf-8")
            loaded = json.loads(path.read_bytes())
            matrix.verify(loaded)


    def test_coimport_with_inventory_collect_no_run_collision(self):
        # Importing inventory/collect.py binds sys.modules['run'] to tools/compat/surface/run.py.
        # matrix.py must still load tests/kernel/cost/run.py cleanly without collision.
        probe = (
            "import pathlib, sys\n"
            "root = pathlib.Path(sys.argv[1]).resolve()\n"
            "sys.path.insert(0, str(root / 'tests/kernel/inventory'))\n"
            "import collect\n"
            "assert collect.public is not None\n"
            "assert pathlib.Path(sys.modules['run'].__file__).resolve() == "
            "(root / 'tools/compat/surface/run.py').resolve()\n"
            "sys.path.insert(0, str(root / 'tests/kernel/cost'))\n"
            "import matrix, test_matrix\n"
            "assert pathlib.Path(matrix.r1_cost.__file__).resolve() == "
            "(root / 'tests/kernel/cost/run.py').resolve()\n"
            "assert pathlib.Path(sys.modules['run'].__file__).resolve() == "
            "(root / 'tools/compat/surface/run.py').resolve()\n"
            "matrix.verify(test_matrix.make_synthetic_matrix())\n"
            "print('COIMPORT_OK')\n"
        )
        proc = subprocess.run(
            [sys.executable, "-B", "-c", probe, str(matrix.ROOT)],
            capture_output=True, text=True, timeout=30, check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("COIMPORT_OK", proc.stdout)

if __name__ == "__main__":
    unittest.main(verbosity=2)
