"""The declared target of a traced generic operand is not a runtime dispatch proof."""
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from generic_sites import collect, decode, local_contexts, priority, project
from instances import Instances
from paths import Graph


class GenericSites(unittest.TestCase):
    def setUp(self):
        audit = self.audit = Instances.__new__(Instances)
        graph = audit.graph = Graph.__new__(Graph)
        graph.modules = {"Impl": "00000000-0000-0000-0000-000000000001"}
        graph.forward = {("Ref", "Box`1"): "Impl", ("Ref", "Pair`2"): "Impl"}
        self.key = ("Impl", "06000001")
        self.sig = "cc=30 arity=1 required=1 (!0)->!!0"
        graph.defs = {("Impl", "Box`1", "method", "Map", self.sig): ["06000001"]}
        audit.shapes = {self.key: [1, 1, False, True]}
        self.call = dict(identity="Ref, Version=10.0.0.0", type="Box`1", name="Map",
                         signature=self.sig, method="06000001", caller="Client::Run",
                         site="IL_0000", op="28", token="2B000001",
                         instantiation="class [Ref]Box`1<class [Ref]Pair`2<Int32,String>> method<UInt32>")

    def test_reference_and_method_scopes(self):
        result = decode(self.audit, self.key, self.call)
        self.assertEqual(result["type_arguments"], ("class [Impl]Pair`2<Int32,String>",))
        self.assertEqual(result["method_arguments"], ("UInt32",))
        self.assertTrue(result["closed"])
        self.assertEqual(result["resolution"], "direct")
        self.call.update(instantiation="class [Ref]Box`1<Int32> method<!!0>")
        self.assertFalse(decode(self.audit, self.key, self.call)["closed"])

    def test_exact_definition_and_arity(self):
        for updates in [dict(token="0A000001"), dict(signature="(!0)->!!0"),
                        dict(instantiation="class [Other]Box`1<Int32> method<Int32>"),
                        dict(instantiation="class [Ref]Box`1<Int32,Int32> method<Int32>"),
                        dict(instantiation="class [Ref]Box`1<Int32> method<>"),
                        dict(instantiation="class [Ref]Box`1<Int32> method<Int32,String>")]:
            with self.subTest(updates=updates), self.assertRaises(ValueError):
                decode(self.audit, self.key, self.call | updates)
        with self.assertRaisesRegex(ValueError, "wrong definition"):
            decode(self.audit, ("Other", self.key[1]), self.call)

    def test_method_spec_only(self):
        signature = "cc=10 arity=1 required=0 ()->!!0[]"
        self.audit.graph.defs = {("Ref", "Array", "method", "Empty", signature): ["06000001"]}
        call = self.call | dict(type="Array", name="Empty", signature=signature, instantiation="method<Int64>")
        self.audit.shapes[("Ref", self.key[1])] = [0, 1, False, False]
        result = decode(self.audit, ("Ref", self.key[1]), call)
        self.assertEqual((result["type_arguments"], result["method_arguments"]), ((), ("Int64",)))

    def test_callvirt_not_a_direct_instance(self):
        call = self.call | dict(op="6F")
        caller, site, _, stamp = priority.site(call)
        row = dict(assembly_identity=call["identity"], type=call["type"], name=call["name"],
                   signature=self.sig, module=self.key[0], tokens=self.key[1], task="TASK-029",
                   candidate="review_managed_body", static="IL", observed="NATIVE",
                   witness=f"Entry -> {caller}@{site}/{stamp}")
        calls = [call, call | dict(site="IL_0005"), call | dict(site="IL_000A",
                instantiation="class [Ref]Box`1<Int64> method<UInt32>")]
        entries = {(c["method"], c["site"]): {"Entry", "Other"} for c in calls}
        counts, results = collect(self.audit, [row], calls, entries, {})
        self.assertEqual(counts["traced_sites"], 3)
        self.assertEqual(counts["closed_reference_instances"], 2)
        self.assertEqual(counts["direct_closed_instances"], 0)
        self.assertEqual(counts["direct_closed_declarations"], 0)
        self.assertEqual([s["witness"] for s in results[0]["sites"]], [True, False, False])
        for changed in (row | dict(witness="different"), row | dict(assembly_identity="Ref, Version=9.0.0.0")):
            with self.assertRaisesRegex(ValueError, "witness"):
                collect(self.audit, [changed], calls, entries, {})

    def test_local_method_spec_uses_same_target_entry_site_and_scope(self):
        raw = [["method", "Client", "Entry", "", "06000005"],
               ["edge", 22, "call", "2B000006", "Int64,Single", "06000001"],
               ["edge", 29, "call", "2B000007", "Int32,Double", "06000002"]]
        trace = dict(method="06000005", site="IL_0016", opcode="28", token="2B000006", entry="Entry")
        contexts = local_contexts(raw, [trace, trace | dict(token="2B000007", site="IL_001D")])
        site = decode(self.audit, self.key, self.call | dict(instantiation="class [Ref]Box`1<!!1> method<!!0>"))
        site["entries"] = ["Entry"]
        actual, = project(self.audit, site, contexts)
        self.assertEqual(actual["type_arguments"], ("Single",))
        self.assertEqual(actual["method_arguments"], ("Int64",))
        for change in (dict(entry="Other"), dict(site="IL_0017"), dict(token="2B000007"),
                       dict(method="06000004"), dict(opcode="6F")):
            wrong = local_contexts(raw, [trace | change])
            self.assertEqual(list(project(self.audit, site, wrong)), [])
        for spec in ("!!0,Single", "UInt64"):
            raw[1][4] = spec
            self.assertEqual(list(project(self.audit, site, local_contexts(raw, [trace]))), [])


class SignedSites(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not hasattr(cls, "report"):
            raise unittest.SkipTest("pass --signed FILE to check a bcl-signed replay")
        cls.data = json.loads(cls.report.read_bytes())

    def test_signed_partition(self):
        self.assertEqual(self.data["batch"], "bcl-signed")
        self.assertEqual(self.data["status"], "TRACED_REFERENCE_ONLY")
        self.assertEqual(self.data["inputs"]["migration.csv"],
                         "40137f84d05ea362deecc51ebe0fb4da646a3a69ae258e16e9e3c5f39b5d7cf0")
        rows = self.data["declarations"]
        self.assertEqual(len(rows), 2331)
        identities = {(row["assembly"], row["owner"], row["name"], row["signature"]) for row in rows}
        self.assertEqual(len(identities), len(rows))
        for row in rows:
            self.assertEqual(sum(s["witness"] for s in row["sites"]), 1)
            for site in row["sites"]:
                if site["opcode"] == "callvirt" or row["interface"] and row["virtual"]:
                    self.assertNotEqual(site["resolution"], "direct")
                if not site["closed"]:
                    self.assertTrue(site["potential_contexts"])

    def test_direct_and_constrained_examples(self):
        # Priority/NamedMath32.cs and NumericCreation32.cs use opposite generic
        # argument orders. The IFloatingPoint slot is not a concrete dispatch.
        slots = set()
        lists = set()
        for row in self.data["declarations"]:
            if row["owner"] == "System.Collections.Generic.List`1" and row["name"] == "Add":
                self.assertEqual((row["module"], row["definition"]), ("System.Private.CoreLib", "0600A450"))
                lists.update((s["opcode"], tuple(s["type_arguments"])) for s in row["sites"])
            if row["owner"] != "System.Numerics.IFloatingPoint`1":
                continue
            for site in row["sites"]:
                for context in site.get("potential_contexts", []):
                    self.assertNotEqual(site["resolution"], "direct")
                    slots.add((site["caller"], *context["type_arguments"], *context["method_arguments"]))
        self.assertIn(("callvirt", ("Int32",)), lists)
        self.assertIn(("NamedMath32Cases::Convert", "Double", "Int32"), slots)
        self.assertIn(("NamedMath32Cases::Convert", "Single", "Int32"), slots)
        self.assertIn(("NumericCreation32Cases::ConvertInteger", "Double", "Int32"), slots)
        self.assertIn(("NumericCreation32Cases::NativeInteger", "Single", "Int64"), slots)


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--signed":
        SignedSites.report = Path(sys.argv[2])
        del sys.argv[1:]
    unittest.main()
