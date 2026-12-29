"""Synthetic graph controls. Run python -B tests/compat/bcl_audit/test_potential.py under Python 3.11+.

Only checked-in evidence is required. Exit 0 only if all controls pass.
"""
from collections import Counter
import json
from itertools import permutations
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
import frozen
from potential import BUDGET, REVIEWED, STATUS, Source, digest, reviewed_inputs
from potential_graph import Potential, encoded, partition
from verify_potential import BATCHES, verify

A = ("A", "06000001", (), ())
B = ("B", "06000001", (), ())
X = ("A", "06000002", ("Int32",), ())
Y = ("A", "06000002", ("String",), ())
Z = ("A", "06000002", (), ("Int32",))
M = ("A", "06000007", (), ())
F = ("A", "06000008", (), ())


class Controls(unittest.TestCase):
    def setUp(self):
        self.calls = {
            A: [(2, "direct", X), (5, "direct", X), (7, "direct", M), (12, "interface", F)],
            B: [(0, "direct", Y), (6, "direct", Z), (11, "dynamic_or_address", F)],
            X: [(1, "direct", Y), (6, "unknown_member", None)],
            Y: [(0, "direct", X), (5, "direct", M), (10, "indirect", None)],
            Z: [(1, "unknown_arguments", None)],
            M: [(3, "direct", M), (8, "unknown_owner", None)],
        }
        self.roots = [A, A, B]
        self.audit = Potential(self.roots, lambda x: self.calls[x], 6)

    def test_identities_and_aliases(self):
        self.assertEqual(len({encoded(n) for n in (A, B, X, Y, Z)}), 5)
        self.assertEqual(self.audit.hits[M], 7)
        self.assertEqual(self.audit.hits[Z], 4)
        self.assertEqual(self.audit.distinct(self.audit.hits[M]), 2)
        self.assertEqual(self.audit.hits[X], self.audit.hits[Y])
        self.assertNotIn(F, self.audit.hits)
        self.assertEqual(self.audit.totals([X, M, Y]), (3, 2))

    def test_shortest_reverse_and_parallel_sites(self):
        for n in self.audit.hits:
            self.audit.check_reverse(n)
        self.assertEqual(self.audit.chain(M), [(A, 7, M)])
        self.assertEqual(self.audit.chain(X), [(A, 2, X)])
        self.assertEqual(self.audit.chain(A), [])
        self.assertEqual(len(self.audit.sites), 9)

    def test_all_stops_counted_no_indirect_fanout(self):
        self.assertEqual(Counter(s[2] for s in self.audit.stopped),
                         Counter(interface=1, dynamic_or_address=1, unknown_member=1, indirect=1,
                                 unknown_arguments=1, unknown_owner=1))
        self.assertEqual(self.audit.totals([A, B]), (3, 2))
        with self.assertRaises(ValueError):
            Potential(self.roots, lambda x: self.calls[x], 5)
        with self.assertRaises(ValueError):
            Potential([A], lambda x: [(1, "direct", X), (1, "direct", X)], 5)

    def test_selected_frontier_does_not_erase_full_graph(self):
        # X and Y share a cycle. Marking both excludes their downstream branches
        # from the first-marker subset without changing the full root set.
        scope = Source.__new__(Source)
        scope.reach = self.audit
        scope.roots = self.roots
        scope.boundaries = [X, Y, M]
        scope.ranks = {n: i for i, n in enumerate(scope.boundaries, 1)}
        scope.categories = {"IL_Intrinsic": [X, Y], "InternalCall": [M]}
        scope.leaders = set(scope.boundaries)
        scope.focused(6)
        self.assertEqual(scope.front_masks, {X: 3, Y: 4, M: 3})
        self.assertEqual(self.audit.hits[M], 7)
        self.assertEqual(scope.direct_roots[M], 3)

    def test_abort_on_unknown_resolution_and_missing_direct_target(self):
        for status, child in (("unsupported", X), ("direct", None)):
            with self.subTest(status=status), self.assertRaises(ValueError):
                Potential([A], lambda node: [(1, status, child)], 2)

    def test_refuse_runtime_inference_and_table_drift(self):
        with TemporaryDirectory() as directory:
            base = Path(directory)
            m = dict(format=1, evidence="STATIC_POTENTIAL_ONLY", phase="bcl-scale",
                     actual_runtime_failures=1, budget_exceeded=False)
            path = base / "manifest.json"
            path.write_text(json.dumps(m), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "wrong evidence"):
                verify(base)
            m["actual_runtime_failures"] = None
            m["inputs"] = {"summary.json": "e2ee7a88cf677b25a322bd2c3785e37edc0e339974b1141946e978e8c61ca805"}
            m["tables"] = {"instances.csv": {"rows": 1, "sha256": "0" * 64}}
            path.write_text(json.dumps(m), encoding="utf-8")
            (base / "instances.csv").write_text("bad bytes", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "digest drift"):
                verify(base)

    def test_frozen_batches_cannot_be_mixed_or_relabelled(self):
        with TemporaryDirectory() as directory:
            base = Path(directory)
            path = base / "manifest.json"
            (base / "instances.csv").write_bytes(b"bad bytes")
            for phase, other in permutations(REVIEWED, 2):
                payload = (ROOT / "docs/evidence" / phase / "potential-manifest.json").read_bytes()
                path.write_bytes(payload)
                with self.subTest(phase=phase), self.assertRaisesRegex(ValueError, "digest drift instances"):
                    verify(base)
                for old, new in ((phase, other), *zip(REVIEWED[phase], REVIEWED[other])):
                    path.write_bytes(payload.replace(old.encode(), new.encode()))
                    with self.subTest(replaced=old), self.assertRaisesRegex(ValueError, "manifest digest drift"):
                        verify(base)

    def test_same_candidates_different_ledgers(self):
        with TemporaryDirectory() as tmp, patch.object(frozen, "EVIDENCE", Path(tmp) / "archive"), \
                patch.dict(REVIEWED):
            # Every snapshot can have distinct declarations even with identical
            # candidates. Deliberately give the input directory another batch's name.
            report = Path(tmp) / "bcl-scale"
            report.mkdir()
            for source in (ROOT / "docs/evidence").glob("bcl-*/summary.json"):
                archive = frozen.EVIDENCE / source.parent.name
                archive.mkdir(parents=True)
                (archive / source.name).write_bytes(source.read_bytes())
            (report / "migration.csv").write_bytes(b"identical candidate table")
            for phase in ("bcl-scale", "bcl-mixed"):
                evidence = frozen.EVIDENCE / phase
                (report / "ledger.csv").write_bytes(phase.encode())
                summary = json.loads((evidence / "summary.json").read_bytes())
                for key in ("ledger.csv", "migration.csv"):
                    summary["hashes"][key] = digest(report / key)
                saved = evidence / "summary.json"
                saved.write_bytes(json.dumps(summary).encode())
                sample = evidence / "candidate-instances.txt"
                sample.write_bytes(phase.encode())
                REVIEWED[phase] = digest(saved), digest(sample)
            (report / "summary.json").write_bytes(saved.read_bytes())
            self.assertEqual(reviewed_inputs(report)[0], "bcl-mixed")
            for name in ("ledger.csv", "summary.json", "migration.csv"):
                path = report / name
                correct = path.read_bytes()
                path.write_bytes(correct + b" ")
                with self.subTest(drift=name), self.assertRaises(ValueError):
                    reviewed_inputs(report)
                path.write_bytes(correct)
            (report / "ledger.csv").write_bytes(b"bcl-scale")
            with self.assertRaises(ValueError):
                reviewed_inputs(report)
            (report / "summary.json").write_bytes((frozen.EVIDENCE / "bcl-scale/summary.json").read_bytes())
            self.assertEqual(reviewed_inputs(report)[0], "bcl-scale")

    def test_schema_and_unknown_version_rejected(self):
        tools = ROOT / "tools/compat/bcl_audit"
        schema = json.loads((tools / "potential.schema.json").read_bytes())
        fields = schema["properties"]
        self.assertEqual(fields["format"], {"const": 1})
        self.assertEqual(fields["evidence"], {"const": STATUS})
        self.assertEqual(fields["budget"], {"const": BUDGET})
        self.assertEqual(fields["actual_runtime_failures"], {"type": "null"})
        variants = [item["properties"] for item in schema["oneOf"]]
        self.assertCountEqual([v["phase"]["const"] for v in variants], REVIEWED)
        self.assertEqual(BATCHES.keys(), REVIEWED.keys())
        for variant in variants:
            phase, inputs = variant["phase"]["const"], variant["inputs"]["const"]
            folder = ROOT / "docs/evidence" / phase
            proof = json.loads((folder / "potential-manifest.json").read_bytes())
            self.assertEqual(digest(folder / "potential-manifest.json"), BATCHES[phase]["manifest"])
            self.assertEqual(digest(folder / "potential-shortlist.csv"), BATCHES[phase]["sheet"])
            self.assertEqual(inputs["summary.json"], BATCHES[phase]["summary"])
            for name in ("summary.json", "candidate-instances.txt"):
                self.assertEqual(inputs[name], digest(folder / name))
            self.assertEqual(inputs, proof["inputs"])
            self.assertEqual((inputs["summary.json"], inputs["candidate-instances.txt"]), REVIEWED[phase])
        self.assertEqual(set(fields["tables"]["required"]), schema["x-csv-columns"].keys())
        for table, fields in schema["x-csv-columns"].items():
            self.assertEqual(fields[0], "evidence")
            self.assertEqual(len(fields), len(set(fields)))
            self.assertTrue(set(schema["x-csv-key"][table]) <= set(fields))
        with TemporaryDirectory() as directory:
            path = Path(directory)
            for version in (0, 2):
                (path / "manifest.json").write_text(json.dumps({"format": version}), encoding="utf-8")
                with self.subTest(version=version), self.assertRaisesRegex(ValueError, "wrong evidence"):
                    verify(path)

    def test_intrinsic_marker_cannot_double_count(self):
        self.assertEqual(partition("InternalCall", True), "InternalCall")
        self.assertEqual(partition("QCall", False), "QCall")
        self.assertEqual(partition("IL", True), "IL_Intrinsic")
        self.assertEqual(partition("IL", False), "")
        self.assertEqual(partition("NoBody", False), "NoBody")


if __name__ == "__main__":
    unittest.main()
