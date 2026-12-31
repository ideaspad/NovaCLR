"""Trusted local SDK negative controls, including a reversed symbol binding."""
import argparse
import csv
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import product  # noqa: E402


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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "zip", "report"):
        parser.add_argument("--" + name, type=Path, required=True)
    opts = parser.parse_args()
    Tests.root = opts.root
    Tests.archive = opts.zip
    Tests.work = opts.report
    unittest.main(argv=[sys.argv[0]], verbosity=2)
