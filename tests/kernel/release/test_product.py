"""Trusted local SDK negative controls, including a reversed symbol binding."""
import argparse
import csv
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from zipfile import ZipFile, ZipInfo

sys.path.insert(0, str(Path(__file__).resolve().parent))
import product  # noqa: E402
import symbolize  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parents[3]


def read(path):
    return json.loads(path.read_bytes())


class Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not hasattr(cls, "work"):
            raise unittest.SkipTest("supply a trusted product.py output via --report")
        cls.report = read(cls.work / "product.json")
        cls.stage = cls.report["stage"]
        cls.data = cls.archive.read_bytes()
        cls.files = product.package(cls.data, cls.stage, cls.report["zip_sha256"],
                                    cls.report["members_sha256"], cls.root)

    def test_report(self):
        self.assertIs(self.report["release"], False)
        self.assertEqual(set(self.report["checks"]), set(product.STATES))
        self.assertTrue(all(x in ("MISSING", "PARTIAL") for x in self.report["checks"].values()))
        self.assertEqual(len(self.report["blockers"]), len(product.STATES))
        for file, digest in self.report["evidence"].items():
            self.assertEqual(product.sha((self.work / file).read_bytes()), digest)
        with (self.work / "distribution.csv").open(encoding="utf8") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), len(self.files))
        self.assertEqual({r["path"]: r["sha256"] for r in rows},
                         {name: product.sha(data) for name, data in self.files.items()})
        self.assertTrue(all(r["treatment"] == "INTERNAL_DEBUG_ONLY"
                            for r in rows if r["path"].startswith("Debug/")))

    def test_wrong_zip(self):
        with self.assertRaisesRegex(ValueError, "ZIP digest"):
            product.package(self.data, self.stage, "0" * 64, self.report["members_sha256"], self.root)

    def refused(self, files, reason):
        stream = io.BytesIO()
        with ZipFile(stream, "w") as archive:
            for name, data in files.items():
                archive.writestr(name, data)
        raw = stream.getvalue()
        with self.assertRaisesRegex(ValueError, reason):
            product.package(raw, self.stage, product.sha(raw), self.report["members_sha256"], self.root)

    def test_extra_binary(self):
        for name, reason in (("third-party/tool.dll", "unexpected binary"),
                             ("../private.cpp", "invalid ZIP path"),
                             ("release/lib/novaclr.lib", "duplicate Windows"),
                             ("sources/irrelevant.txt", "unreviewed member list")):
            with self.subTest(name=name):
                self.refused(self.files | {name: b"extra"}, reason)

    def test_rehashed_notices(self):
        files = self.files.copy()
        files["sources/LICENSE"] = files["LICENSE"] = b"wrong"
        files[self.stage + "-SHA256SUMS.txt"] = product.checksums(files, "sources/")
        files["SHA256SUMS.txt"] = product.checksums(files)
        self.refused(files, "wrong notice")

    def test_mixed_install(self):
        files = self.files.copy()
        files["Release/lib/novaclr.lib"] = files["Debug/lib/novaclr.lib"]
        self.refused(files, "payload manifest mismatch")

    def test_symbols(self):
        rows = read(self.work / "symbols.json")
        saved = {}
        for name, row in rows.items():
            self.assertEqual(product.sha(self.files[name]), row["sha256"])
            if "private_pdb_sha256" in row:
                key = row["private_pdb_sha256"]
                data = (self.work / "private" / (key + ".pdb")).read_bytes()
                self.assertEqual(product.sha(data), key)
                self.assertEqual(product.pdb_info(data), (row["guid"], row["age"]))
                saved[name] = data
        if not {"Debug/bin/ncr_aot.exe", "Debug/lib/novaclr.lib"} <= saved.keys():
            self.skipTest("no paired debug symbols")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "build-Debug/CMakeFiles/novaclr.dir/novaclr.pdb"
            path.parent.mkdir(parents=True)
            path.write_bytes(saved["Debug/bin/ncr_aot.exe"])
            name = "Debug/lib/novaclr.lib"
            with self.assertRaisesRegex(ValueError, "incompatible PDB"):
                product.symbols({name: self.files[name]}, Path(tmp), Path(tmp))

    def test_rollback(self):
        if "rollback-Release.json" not in self.report["evidence"]:
            self.skipTest("no rollback run")
        for config in ("Debug", "Release"):
            facts = read(self.work / f"rollback-{config}.json")
            parts = [facts[x] for x in ("baseline", "candidate", "restored")]
            self.assertEqual(parts[1]["package"], self.report["zip_sha256"])
            self.assertEqual(parts[0]["package"], parts[2]["package"])
            self.assertEqual(parts[0]["lines"], parts[2]["lines"])
            self.assertIn("simulated downstream failure", parts[1]["lines"])
            self.assertEqual(len({x["generation"] for x in parts}), 3)
            for row in parts:
                self.assertEqual(row["stale_exit"], 22)
                self.assertEqual(row["lines"][-1], "drained 1 closed")


def _make_product_zip(stage, root, tag, notices_bytes=None, include_aot_tool=False):
    """Build a minimal valid local SDK ZIP matching product.package() invariants."""
    license_bytes = (root / "LICENSE").read_bytes()
    if notices_bytes is None:
        notices_bytes = (root / "THIRD_PARTY_NOTICES.txt").read_bytes()
    api_bytes = (root / "include/novaclr/api.h").read_bytes()
    files = {
        "LICENSE": license_bytes,
        "THIRD_PARTY_NOTICES.txt": notices_bytes,
        "README.md": f"# NovaCLR {stage} Unpublished local snapshot ({tag})\n".encode("utf-8"),
        "sources/LICENSE": license_bytes,
        "sources/THIRD_PARTY_NOTICES.txt": notices_bytes,
        "sources/include/novaclr/api.h": api_bytes,
        "sources/src/host/api.cpp": b"NCR_Status ncr_query(void) { return 0; }\n",
        "Debug/include/novaclr/api.h": api_bytes,
        "Debug/lib/novaclr.lib": f"!<arch>\ndebug-{stage}-{tag}\n".encode("ascii"),
        "Release/include/novaclr/api.h": api_bytes,
        "Release/lib/novaclr.lib": f"!<arch>\nrelease-{stage}-{tag}\n".encode("ascii"),
    }
    if include_aot_tool:
        files["Release/bin/ncr_aot.exe"] = f"MZ-aot-{stage}-{tag}".encode("ascii")
    files[f"{stage}-SHA256SUMS.txt"] = product.checksums(files, "sources/")
    files["SHA256SUMS.txt"] = product.checksums(files)
    members_sha = product.sha("\n".join(sorted(files)).encode("utf-8"))
    stream = io.BytesIO()
    with ZipFile(stream, "w") as archive:
        for name in sorted(files):
            archive.writestr(ZipInfo(name), files[name])
    raw = stream.getvalue()
    return raw, product.sha(raw), members_sha


class ProductR9UnitTests(unittest.TestCase):
    def test_r9_inspection_and_r8_prior_rollback(self):
        # Prior R8 may carry historical notices from its own revision while R9 matches current root.
        r8_raw, r8_sha, r8_members = _make_product_zip(
            "R8", REPO_ROOT, "prior", notices_bytes=b"Historical R8 third-party notices\n"
        )
        r9_raw, r9_sha, r9_members = _make_product_zip("R9", REPO_ROOT, "candidate")
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            r8_zip = work / "NovaCLR-R8.zip"
            r9_zip = work / "NovaCLR-R9.zip"
            r8_zip.write_bytes(r8_raw)
            r9_zip.write_bytes(r9_raw)

            # 1. Standalone R9 inspection: honest exit 3, release=False, all 11 checks open.
            out_r9 = work / "out-r9"
            proc = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_zip),
                 "--stage", "R9", "--sha256", r9_sha,
                 "--members-sha256", r9_members, "--out", str(out_r9)],
                capture_output=True, text=True, check=False,
            )
            self.assertEqual(proc.returncode, 3, proc.stderr)
            report = read(out_r9 / "product.json")
            self.assertIs(report["release"], False)
            self.assertEqual(report["stage"], "R9")
            self.assertEqual(report["members_sha256"], r9_members)
            self.assertEqual(set(report["checks"]), set(product.STATES))
            self.assertEqual(len(report["blockers"]), 11)
            self.assertTrue(all(v in ("MISSING", "PARTIAL") for v in report["checks"].values()))
            self.assertEqual(report["checks"]["053.rollback"], "MISSING")

            # 2. R8 -> R9 prior verification + synthetic rollback drill (3 distinct generations).
            mock_rollback = work / "mock_rollback.py"
            (work / "host.c").write_bytes(b"/* synthetic rollback host */\n")
            mock_rollback.write_text(
                "def activate(target, options, role, level, pin, prev):\n"
                "    assert (role, level) in (('baseline', 8), ('candidate', 9), ('restored', 8))\n"
                "    lines = ['Clamp 0 4 10']\n"
                "    if role == 'candidate':\n"
                "        lines.append('simulated downstream failure')\n"
                "    lines.append('drained 1 closed')\n"
                "    return {\n"
                "        'package': pin, 'library': f'lib-{level}', 'header': f'hdr-{level}',\n"
                "        'lines': lines, 'inputs': {'KernelCases.dll': 'ok'},\n"
                "        'imports': ['kernel32.dll'], 'host': f'host-{role}',\n"
                "        'generation': f'gen-{role}-{options.configuration}',\n"
                "        'stale_exit': 22,\n"
                "    }\n",
                encoding="utf-8",
            )
            out_rb = work / "out-r8-r9"
            cases = work / "KernelCases.dll"
            cases.write_bytes(b"cases")
            fx = work / "fx"
            fx.mkdir()
            proc_rb = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_zip),
                 "--stage", "R9", "--sha256", r9_sha, "--members-sha256", r9_members,
                 "--prior", str(r8_zip), "--prior-sha256", r8_sha,
                 "--prior-stage", "R8", "--prior-members-sha256", r8_members,
                 "--rollback-tool", str(mock_rollback), "--cases", str(cases),
                 "--framework", str(fx), "--out", str(out_rb)],
                capture_output=True, text=True, check=False,
            )
            self.assertEqual(proc_rb.returncode, 3, proc_rb.stderr)
            report_rb = read(out_rb / "product.json")
            self.assertIs(report_rb["release"], False)
            self.assertEqual(report_rb["checks"]["053.rollback"], "PARTIAL")
            self.assertTrue(all(v in ("MISSING", "PARTIAL") for v in report_rb["checks"].values()))
            prior_json = read(out_rb / "prior.json")
            self.assertEqual(prior_json["stage"], "R8")
            self.assertEqual(prior_json["digest"], r8_sha)
            self.assertEqual(prior_json["members_sha256"], r8_members)
            for cfg in ("Debug", "Release"):
                rb_cfg = read(out_rb / f"rollback-{cfg}.json")
                self.assertEqual(rb_cfg["baseline"]["package"], rb_cfg["restored"]["package"])
                self.assertEqual(rb_cfg["candidate"]["package"], r9_sha)

    def test_prior_and_inventory_negative_controls(self):
        r8_raw, r8_sha, r8_members = _make_product_zip("R8", REPO_ROOT, "prior")
        r9_raw, r9_sha, r9_members = _make_product_zip("R9", REPO_ROOT, "candidate")
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            r8_zip = work / "r8.zip"
            r9_zip = work / "r9.zip"
            r8_zip.write_bytes(r8_raw)
            r9_zip.write_bytes(r9_raw)

            # Missing --prior-members-sha256 for unpinned R8 prior must fail cleanly.
            bad1 = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_zip),
                 "--stage", "R9", "--sha256", r9_sha, "--members-sha256", r9_members,
                 "--prior", str(r8_zip), "--prior-sha256", r8_sha, "--prior-stage", "R8",
                 "--out", str(work / "bad1")],
                capture_output=True, text=True, check=False,
            )
            self.assertNotEqual(bad1.returncode, 0)
            self.assertNotEqual(bad1.returncode, 3)
            self.assertIn("unreviewed member list", bad1.stderr)

            # Wrong --prior-members-sha256 must fail cleanly.
            bad2 = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_zip),
                 "--stage", "R9", "--sha256", r9_sha, "--members-sha256", r9_members,
                 "--prior", str(r8_zip), "--prior-sha256", r8_sha, "--prior-stage", "R8",
                 "--prior-members-sha256", "0" * 64, "--out", str(work / "bad2")],
                capture_output=True, text=True, check=False,
            )
            self.assertNotEqual(bad2.returncode, 0)
            self.assertNotEqual(bad2.returncode, 3)
            self.assertIn("unreviewed member list", bad2.stderr)

            # Prior stage must be strictly older than candidate stage.
            bad3 = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_zip),
                 "--stage", "R9", "--sha256", r9_sha, "--members-sha256", r9_members,
                 "--prior", str(r8_zip), "--prior-sha256", r8_sha, "--prior-stage", "R9",
                 "--prior-members-sha256", r8_members, "--out", str(work / "bad3")],
                capture_output=True, text=True, check=False,
            )
            self.assertNotEqual(bad3.returncode, 0)
            self.assertNotEqual(bad3.returncode, 3)
            self.assertIn("older than stage", bad3.stderr)

            # --prior-members-sha256 without --prior is a CLI usage error (exit 2).
            bad4 = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_zip),
                 "--stage", "R9", "--sha256", r9_sha, "--members-sha256", r9_members,
                 "--prior-members-sha256", r8_members, "--out", str(work / "bad4")],
                capture_output=True, text=True, check=False,
            )
            self.assertEqual(bad4.returncode, 2)

            # Pinned R3/R4/R7 inventory cannot be overridden with a different digest.
            with self.assertRaisesRegex(ValueError, "unreviewed member list"):
                product.resolve_inventory("R7", "0" * 64)
            self.assertEqual(product.resolve_inventory("R7"), product.INVENTORIES["R7"])
            self.assertEqual(product.resolve_inventory("R7", product.INVENTORIES["R7"]),
                             product.INVENTORIES["R7"])

    def test_symbolize_members_resolution_r3_through_r9(self):
        # Historic R3/R4/R7 backward compatibility (with or without report['members_sha256']).
        for stage, pinned in product.INVENTORIES.items():
            self.assertEqual(symbolize.resolve_members_sha256({"stage": stage}, stage), pinned)
            self.assertEqual(symbolize.resolve_members_sha256(
                {"stage": stage, "members_sha256": pinned}, stage), pinned)
            with self.assertRaisesRegex(ValueError, "pinned"):
                symbolize.resolve_members_sha256(
                    {"stage": stage, "members_sha256": "0" * 64}, stage)

        # R8 and R9 resolution from report['members_sha256'] without KeyError + package validation.
        for stage in ("R8", "R9"):
            raw, zip_sha, members_sha = _make_product_zip(stage, REPO_ROOT, "sym")
            report = {"stage": stage, "zip_sha256": zip_sha, "members_sha256": members_sha}
            resolved = symbolize.resolve_members_sha256(report, stage)
            self.assertEqual(resolved, members_sha)
            self.assertEqual(symbolize.resolve_members_sha256(report, stage, members_sha.upper()),
                             members_sha)
            files = product.package(raw, stage, zip_sha, resolved, REPO_ROOT)
            self.assertIn("sources/src/host/api.cpp", files)

            # Disagreement between CLI override and report must be rejected.
            with self.assertRaisesRegex(ValueError, "disagrees with product report"):
                symbolize.resolve_members_sha256(report, stage, "f" * 64)

            # Missing both report['members_sha256'] and override raises ValueError (not KeyError).
            with self.assertRaisesRegex(ValueError, f"missing members digest for {stage}"):
                symbolize.resolve_members_sha256({"stage": stage}, stage)

    def test_performance_matrix_ingestion_and_negative_controls(self):
        cost_dir = str(REPO_ROOT / "tests/kernel/cost")
        if cost_dir not in sys.path:
            sys.path.insert(0, cost_dir)
        import test_matrix

        r9_raw, r9_sha, r9_members = _make_product_zip("R9", REPO_ROOT, "perf", include_aot_tool=True)
        files = product.package(r9_raw, "R9", r9_sha, r9_members, REPO_ROOT)
        lib_sha = product.sha(files["Release/lib/novaclr.lib"])
        api_sha = product.sha(files["Release/include/novaclr/api.h"])
        tool_sha = product.sha(files["Release/bin/ncr_aot.exe"])
        matrix_data = test_matrix.make_synthetic_matrix(lib_sha=lib_sha, api_sha=api_sha, tool_sha=tool_sha)

        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            perf_dir = work / "perf"
            perf_dir.mkdir()
            (perf_dir / "matrix.json").write_text(json.dumps(matrix_data), encoding="utf-8")

            # Valid receipt transitions 053.performance MISSING -> PARTIAL, keeps release=False.
            r9_zip = work / "r9.zip"
            r9_zip.write_bytes(r9_raw)
            out_dir = work / "out-perf"
            # Omit Release/bin/ncr_aot.exe? Here we use verify_performance directly (no dumpbin on synthetic PE),
            # plus full CLI run on a library-only ZIP to test product.py --performance end-to-end.
            receipt = product.verify_performance(perf_dir, files, REPO_ROOT)
            self.assertIs(receipt["budgets_approved"], False)
            self.assertEqual(receipt["artifacts"]["win_x64_novaclr_lib"]["sha256"], lib_sha)
            self.assertEqual(receipt["artifacts"]["win_x64_ncr_aot_exe"]["sha256"], tool_sha)

            # Negative: mismatched ncr_aot.exe digest rejected.
            bad_tool_data = test_matrix.make_synthetic_matrix(lib_sha=lib_sha, api_sha=api_sha, tool_sha="f" * 64)
            bad_tool_dir = work / "bad-tool"
            bad_tool_dir.mkdir()
            (bad_tool_dir / "matrix.json").write_text(json.dumps(bad_tool_data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "aot tool mismatch"):
                product.verify_performance(bad_tool_dir, files, REPO_ROOT)

            # Negative: foreign novaclr.lib rejected.
            bad_lib_data = test_matrix.make_synthetic_matrix(lib_sha="e" * 64, api_sha=api_sha, tool_sha=tool_sha)
            bad_lib_dir = work / "bad-lib"
            bad_lib_dir.mkdir()
            (bad_lib_dir / "matrix.json").write_text(json.dumps(bad_lib_data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "library mismatch"):
                product.verify_performance(bad_lib_dir, files, REPO_ROOT)

            # Negative: foreign api.h rejected.
            bad_api_data = test_matrix.make_synthetic_matrix(lib_sha=lib_sha, api_sha="d" * 64, tool_sha=tool_sha)
            bad_api_dir = work / "bad-api"
            bad_api_dir.mkdir()
            (bad_api_dir / "matrix.json").write_text(json.dumps(bad_api_data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "header mismatch"):
                product.verify_performance(bad_api_dir, files, REPO_ROOT)

            # Full CLI product.py --performance end-to-end on library-only R9 ZIP.
            r9_no_tool_raw, r9_nt_sha, r9_nt_members = _make_product_zip("R9", REPO_ROOT, "perf-cli")
            nt_files = product.package(r9_no_tool_raw, "R9", r9_nt_sha, r9_nt_members, REPO_ROOT)
            nt_matrix = test_matrix.make_synthetic_matrix(
                lib_sha=product.sha(nt_files["Release/lib/novaclr.lib"]),
                api_sha=product.sha(nt_files["Release/include/novaclr/api.h"]),
            )
            cli_perf_dir = work / "cli-perf"
            cli_perf_dir.mkdir()
            (cli_perf_dir / "matrix.json").write_text(json.dumps(nt_matrix), encoding="utf-8")
            r9_nt_zip = work / "r9-nt.zip"
            r9_nt_zip.write_bytes(r9_no_tool_raw)
            proc = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_nt_zip),
                 "--stage", "R9", "--sha256", r9_nt_sha, "--members-sha256", r9_nt_members,
                 "--performance", str(cli_perf_dir), "--out", str(out_dir)],
                capture_output=True, text=True, check=False,
            )
            self.assertEqual(proc.returncode, 3, proc.stderr)
            report = read(out_dir / "product.json")
            self.assertIs(report["release"], False)
            self.assertEqual(report["checks"]["053.performance"], "PARTIAL")
            self.assertEqual(len(report["blockers"]), 11)
            self.assertIn("performance.json", report["evidence"])
            self.assertTrue(all(v in ("MISSING", "PARTIAL") for v in report["checks"].values()))

            # Negative CLI: tampered static AOT compiled_entries == 0 rejected.
            aot_row = next(r for r in nt_matrix["processes"] if r["path"] == "x64_aot_scalar_clamp")
            aot_row["raw"]["sample"]["compiled_entries"] = 0
            tampered_dir = work / "tampered-perf"
            tampered_dir.mkdir()
            (tampered_dir / "matrix.json").write_text(json.dumps(nt_matrix), encoding="utf-8")
            bad_proc = subprocess.run(
                [sys.executable, "-B", str(Path(product.__file__)),
                 "--root", str(REPO_ROOT), "--zip", str(r9_nt_zip),
                 "--stage", "R9", "--sha256", r9_nt_sha, "--members-sha256", r9_nt_members,
                 "--performance", str(tampered_dir), "--out", str(work / "out-bad-perf")],
                capture_output=True, text=True, check=False,
            )
            self.assertNotEqual(bad_proc.returncode, 0)
            self.assertNotEqual(bad_proc.returncode, 3)


    def test_inventory_and_performance_coimport_no_run_collision(self):
        # Importing gaps/collect (which populates sys.modules['run'] with surface/run.py)
        # before product.verify_performance() must not break matrix.py's cost/run.py import.
        r9_raw, r9_sha, r9_members = _make_product_zip("R9", REPO_ROOT, "coimport")
        files = product.package(r9_raw, "R9", r9_sha, r9_members, REPO_ROOT)
        cost_dir = str(REPO_ROOT / "tests/kernel/cost")
        if cost_dir not in sys.path:
            sys.path.insert(0, cost_dir)
        import test_matrix

        matrix_data = test_matrix.make_synthetic_matrix(
            lib_sha=product.sha(files["Release/lib/novaclr.lib"]),
            api_sha=product.sha(files["Release/include/novaclr/api.h"]),
        )
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            r9_zip = work / "r9.zip"
            r9_zip.write_bytes(r9_raw)
            perf_dir = work / "perf"
            perf_dir.mkdir()
            (perf_dir / "matrix.json").write_text(json.dumps(matrix_data), encoding="utf-8")
            probe = (
                "import pathlib, sys\n"
                "root = pathlib.Path(sys.argv[1]).resolve()\n"
                "sys.path.insert(0, str(root / 'tests/kernel/inventory'))\n"
                "import gaps\n"
                "sys.path.insert(0, str(root / 'tests/kernel/release'))\n"
                "import product\n"
                "files = product.package(pathlib.Path(sys.argv[2]).read_bytes(), 'R9', "
                "sys.argv[3], sys.argv[4], root)\n"
                "receipt = product.verify_performance(pathlib.Path(sys.argv[5]), files, root)\n"
                "assert receipt['budgets_approved'] is False\n"
                "print('COMBINED_OK')\n"
            )
            proc = subprocess.run(
                [sys.executable, "-B", "-c", probe, str(REPO_ROOT), str(r9_zip),
                 r9_sha, r9_members, str(perf_dir)],
                capture_output=True, text=True, timeout=30, check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("COMBINED_OK", proc.stdout)

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "zip", "report"):
        parser.add_argument("--" + name, type=Path, required=True)
    opts = parser.parse_args()
    Tests.root = opts.root
    Tests.archive = opts.zip
    Tests.work = opts.report
    unittest.main(argv=[sys.argv[0]], verbosity=2)
