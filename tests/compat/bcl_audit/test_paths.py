"""Attribution is about the executed method body, not a matching result."""
from collections import Counter
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from paths import Graph, attribute, impacts, observed_paths, verify_runtime
from report import check_capture
from returns import reconcile
from ablate import check_failure
from effects import check_trace
from impact import reverse_paths, roots

FROZEN = Path(__file__).resolve().parents[3] / "docs/evidence/bcl-054"


class Tests(unittest.TestCase):
    def test_exact_removal_diagnostic_and_write_order(self):
        for name in ("Fix", "Int", "Len"):
            stderr = (FROZEN / (name + ".log.txt")).read_bytes().split(b"\n", 1)[1]
            check_failure(name, 1, stderr)
            with self.assertRaises(ValueError):
                check_failure(name, 1, stderr.replace(b"IL_", b"XX_", 1))
        trace = FROZEN / "effects-trace.tsv"
        check_trace(trace)
        with TemporaryDirectory() as tmp:
            replay = Path(tmp) / "trace.tsv"
            replay.write_bytes(trace.read_bytes() * 2)
            with self.assertRaises(ValueError):
                check_trace(replay)

    def test_verified_managed_return_chain(self):
        graph = Graph.__new__(Graph)
        parent, child = ("Core", "06000001"), ("Core", "06000002")
        graph.methods = {parent: ["Int", "Sign", "", parent[1], "IL"],
                         child: ["Math", "Sign", "", child[1], "IL"]}
        graph.calls = [(parent, 1, "call", child[1], "", child[1])]
        nested = ["Entry", "core", parent[1], "IL_0001", child[1], "core", child[1], "Math::Sign"]
        first = ["Entry", "app", "06000001", "IL_002A", "0A000001", "core", parent[1], "Int::Sign"]
        dispatch = Counter({("Entry", "06000001", "IL_002A", "0A000001", parent[1], "Int::Sign"): 1})

        def check(rows):
            return reconcile(graph, "app", {"core": "Core"}, rows, dispatch)

        self.assertEqual(set(check([nested, first])), {parent, child})
        self.assertEqual(set(check([first])), {parent})  # No inference from static edges.
        for bad in ([nested], [first, first], [first, nested], [nested, nested, first]):
            with self.assertRaises(ValueError):
                check(bad)
        for column, value in ((0, "Other"), (1, "alien"), (2, child[1]), (3, "IL_0002"),
                              (4, parent[1]), (5, "app"), (6, parent[1]), (7, "Int::Sign")):
            altered = list(nested)
            altered[column] = value
            with self.assertRaises(ValueError):
                check([altered, first])

    def test_same_token_in_two_modules_and_accessors(self):
        graph = Graph.__new__(Graph)
        graph.forward = {}
        graph.defs = {("A", "T", "property", "P", "s"): [["06000001", "06000002"]],
                      ("B", "T", "method", "M", "s"): ["06000001"],
                      ("B", "T", "field", "F", "s"): ["04000001"]}
        self.assertEqual(graph.find("A", "T", "property", "P", "s"),
                         [("A", "06000001"), ("A", "06000002")])
        self.assertEqual(graph.find("B", "T", "method", "M", "s"), [("B", "06000001")])
        self.assertFalse(graph.find("A", "T", "method", "M", "s"))
        self.assertEqual(observed_paths("field", False, False), ["UNKNOWN"])

    def test_reject_wrong_image_and_forged_capture(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "System.Private.CoreLib.dll").write_bytes(b"wrong patch")
            with self.assertRaisesRegex(ValueError, "wrong implementation"):
                verify_runtime(folder)
            (folder / "scan.jsonl").write_text("[]", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "wrong capture"):
                check_capture(folder)

    def test_forwarder_and_cycle(self):
        graph = Graph.__new__(Graph)
        graph.forward = {("Ref", "T"): "Impl"}
        self.assertEqual(graph.normalize("class [Ref]T+Nested"), "class [Impl]T+Nested")
        graph.forward["Impl", "T"] = "Ref"
        with self.assertRaisesRegex(ValueError, "forward cycle"):
            graph.resolve("Ref", "T")

    def test_direct_entry_and_native_dispatch_overlap(self):
        self.assertEqual(observed_paths("IL", True, True), ["NATIVE", "ORIGINAL"])
        self.assertEqual(observed_paths("IL", False, False), ["UNKNOWN"])

    def test_same_output_different_origins(self):
        cases = [("INDEX", "6"), ("BUILTIN", "6"), ("UNKNOWN", "6")]
        self.assertFalse(any(attribute(source, "IL") == "ORIGINAL" for source, _ in cases))
        for backend in ("INTERPRETER", "AOT"):
            self.assertEqual(attribute(backend, "IL"), "ORIGINAL")
        self.assertRaises(ValueError, attribute, "INTERPRETER", "InternalCall")
        self.assertRaises(ValueError, attribute, "INVENTED", "IL")

    def test_diamond_cycle_and_dynamic(self):
        edges = {1: [2, 3, 4], 2: [1, 3], 3: [4], 5: [4]}
        result = impacts({"A": [1, 2], "B": [5]}, edges, {4, 9})
        self.assertEqual(result[4], 2)
        self.assertEqual(result[9], 0)

    def test_static_union_excludes_dynamic_and_duplicate_accessors(self):
        edges = [dict(module="M", caller=a, target="M:" + b, il="3", resolution=kind)
                 for a, b, kind in [("1", "2", "direct"), ("2", "1", "direct"),
                                    ("2", "4", "direct"), ("2", "4", "direct"),
                                    ("3", "4", "direct"), ("5", "4", "dynamic_or_address")]]
        via = reverse_paths(edges, ["M:4", "M:4"])
        ledger = [dict(module="M", tokens=t, kind="property") for t in ["1 2", "3", "5"]]
        self.assertEqual([hit for hit, _ in roots(ledger, via)], [(1, "M:2"), (1, "M:3")])
        self.assertNotIn("M:5", via)
        self.assertEqual(via["M:1"], (2, "M:2", 3))


if __name__ == "__main__":
    unittest.main()
