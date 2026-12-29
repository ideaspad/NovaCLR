"""Reject ISA credit when a host, reference, declaration or individual call changes."""
import json
from pathlib import Path
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools/compat/coverage"))
import isa_refs
import isa_pointer_refs


class IsaEvidence(unittest.TestCase):
    suite = isa_refs
    count = 7258

    @classmethod
    def setUpClass(cls):
        cls.report = json.loads(cls.suite.ARCHIVE.read_bytes())

    def test_complete(self):
        self.assertEqual(len(self.suite.check_record(self.report)), self.count)

    def test_host_alias(self):
        with self.assertRaisesRegex(ValueError, "host"):
            self.suite.check_record(dict(self.report, plain=self.report["native"]))

    def test_software_environment(self):
        for key, value in [("reference_environment", {"DOTNET_EnableHWIntrinsic": "1"}),
                           ("sdk", "0.0.0"), ("runtime", "10.0.13"), ("inputs", {})]:
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "environment"):
                self.suite.check_record(dict(self.report, **{key: value}))

    def test_artifact(self):
        for key in ("image", "reference", "members"):
            artifacts = dict(self.report["artifacts"], **{key: "1" * 64})
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "drift"):
                self.suite.check_record(dict(self.report, artifacts=artifacts))

    def test_host_output(self):
        for key in ("raw", "traced", "plain"):
            results = dict(self.report["results"], **{key: "f" * 64})
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "execution"):
                self.suite.check_record(dict(self.report, results=results))

    def test_missing_site(self):
        with self.assertRaisesRegex(ValueError, "incomplete"):
            self.suite.check_record(dict(self.report, sites=self.report["sites"][:-1]))

    def test_wrong_member(self):
        for field in ("entry", "caller", "method", "token", "binding"):
            rows = self.report["sites"].copy()
            rows[0] = dict(rows[0], **{field: rows[1][field]})
            with self.subTest(field=field), self.assertRaises(ValueError):
                self.suite.check_record(dict(self.report, sites=rows))

    def test_relocated_instruction(self):
        rows = self.report["sites"].copy()
        rows[0] = dict(rows[0], site="IL_FFFF")
        with self.assertRaisesRegex(ValueError, "metadata location"):
            self.suite.check_record(dict(self.report, sites=rows))


class PointerIsaEvidence(IsaEvidence):
    suite = isa_pointer_refs
    count = 1756

    def test_rejected_mutant(self):
        for field in self.report["rejections"]:
            rejected = dict(self.report["rejections"], **{field: "f" * 64})
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "rejection"):
                self.suite.check_record(dict(self.report, rejections=rejected))

    def test_distinct_artifacts(self):
        with self.assertRaisesRegex(ValueError, "drift"):
            self.suite.check_record(dict(self.report, artifacts=json.loads(isa_refs.ARCHIVE.read_bytes())["artifacts"]))

    def test_wrong_decode(self):
        with self.assertRaisesRegex(ValueError, "drift"):
            self.suite.check_record(dict(self.report, artifacts=dict(self.report["artifacts"], calls="f" * 64)))


if __name__ == "__main__":
    unittest.main()
