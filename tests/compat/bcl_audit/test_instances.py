"""Static instance analysis is separate from actual dispatch."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from instances import Instances, arguments, close, walk, classify
from paths import Graph


class Tests(unittest.TestCase):
    def test_nested_lists_arrays_and_variables(self):
        self.assertEqual(arguments("class [A]T`2<!0,!!0>,Int32[rank=2,sizes=,bounds=]"),
                         ("class [A]T`2<!0,!!0>", "Int32[rank=2,sizes=,bounds=]"))
        self.assertIsNone(arguments("class [A]Bad`1<Int32"))
        self.assertEqual(close(("!0", "!!0", "!!1[]"), ("Int32",), ("String", "Byte")),
                         ("Int32", "String", "Byte[]"))
        self.assertIsNone(close(("!!1",), (), ("String",)))
        self.assertIsNone(close(("!0",), ("!1",), ()))

    def test_dispatch_is_not_direct(self):
        self.assertEqual(classify("callvirt", False, False), "dynamic_or_address")
        self.assertEqual(classify("call", True, True), "interface")
        self.assertEqual(classify("ldftn", False, False), "dynamic_or_address")
        self.assertEqual(classify("call", False, True), "direct")
        self.assertEqual(classify("call", False, False), "direct")

    def test_instances_cycles_and_budget(self):
        a = ("M", "06000001", ("Int32",), ())
        b = ("M", "06000001", ("String",), ())
        c = ("N", "06000001", ("String",), ())
        edges = {a: [(0, "direct", b), (1, "direct", b), (2, "interface", c)],
                 b: [(3, "direct", a)]}
        self.assertEqual(list(walk(a, edges.get, 2)), [a, b])
        with self.assertRaisesRegex(ValueError, "budget"):
            list(walk(a, edges.get, 1))

    def test_generic_signature_uses_open_slots_and_exact_arity(self):
        audit = Instances.__new__(Instances)
        audit.graph = Graph.__new__(Graph)
        audit.graph.forward = {("Ref", "T`1"): "Impl"}
        audit.graph.defs = {("Impl", "T`1", "method", "Run", "(!0,!!0)"): ["06000001"]}
        audit.shapes = {("Impl", "06000001"): [1, 1, True, True]}
        ref = ["class [Ref]T`1<!!0>", "Run", "(!0,!!0)"]
        caller = ("A", "06000001")
        self.assertEqual(audit.resolve(caller, "call", "!0", ref),
                         ("interface", ("Impl", "06000001", ("!!0",), ("!0",))))
        self.assertEqual(audit.resolve(caller, "call", "", ref), ("unknown_arguments", None))
        self.assertEqual(audit.resolve(caller, "call", "!0", ref[:2] + ["(!!0,!0)"]),
                         ("unknown_member", None))


if __name__ == "__main__":
    unittest.main()
