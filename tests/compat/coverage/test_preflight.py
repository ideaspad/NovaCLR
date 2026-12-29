"""Offline preflight controls. Does not run a VM or approve a release."""
from copy import deepcopy
import json
from pathlib import Path
import sys
import unittest
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools/compat/coverage"))
from preflight import KEY, check_sdk, classify, decode_gaps, digest, read_rows, write_worklists


class PreflightTests(unittest.TestCase):
    def test_task_worklists(self):
        rows = [["TASK-%03d" % owner, "", scope, "NO_CASE_INDEX", "A", "C", "method", "M", sig]
                for owner, scope, sig in ((34, "public", "i8"), (24, "public", "i4"),
                                          (24, "public", "i2"), (33, "protected", "r4"))]
        with TemporaryDirectory() as temp:
            root = Path(temp)
            with self.assertRaisesRegex(ValueError, "duplicate"):
                write_worklists(root, rows + [["TASK-025", *rows[0][1:]]])
            with self.assertRaisesRegex(ValueError, "task name"):
                write_worklists(root, [["../bad", *rows[0][1:]]])
            self.assertEqual(write_worklists(root, rows), 3)
            by_task = root / "by-task"
            merged = []
            for group in read_rows(by_task / "index.csv"):
                file = by_task / (group["task"] + ".csv")
                self.assertEqual(digest(file), group["sha256"])
                part = read_rows(file)
                self.assertEqual(len(part), int(group["count"]))
                self.assertTrue(all(row["task"] == group["task"] for row in part))
                merged.extend(part)
            self.assertEqual(merged, read_rows(root / "members.csv"))
            self.assertEqual(len(merged), len(rows))
            self.assertEqual(merged[:3], read_rows(root / "TASK-024-033.csv"))

    def test_member_sources(self):
        rows = read_rows(HERE / "evidence.csv")
        declarations = {"public": {}, "protected": {}}
        for row in rows:
            key = tuple(row[k] for k in KEY)
            # Synthetic inventory for offline corruption tests. Real field
            # flags are read from each reference assembly by test_coverage.
            flags = 0x10 if row["opcode"] in ("7E", "7F", "80") else 0
            declarations[row["scope"]][key] = (row["task"], "", "", flags)
        cases = classify(rows, declarations)
        field = next(r for r in rows if r["kind"] == "field" and r["scope"] == "protected" and
                     r["level"] == "MANAGED_CASE")
        key = tuple(field[k] for k in KEY)
        for flags in (None, 0x14, 0x44):
            forged = deepcopy(declarations)
            forged["protected"][key] = (field["task"], "", "Family", flags)
            with self.assertRaisesRegex(ValueError, "field storage"):
                classify(rows, forged)
        actual = next(i for i, row in enumerate(rows) if row["source"] == "compat_priority")
        for field, value in (("site", "IL_FFFFFFFF"), ("caller", "Unknown::Case#06000001"),
                             ("instantiation", "invented")):
            with self.subTest(priority_field=field), self.assertRaisesRegex(ValueError, "priority claim"):
                altered = rows.copy()
                altered[actual] = dict(rows[actual], **{field: value})
                classify(altered, declarations)
        self.assertEqual(len(cases["MANAGED_CASE"]), 30434)
        for name, count in (("compat_priority_isa_refs", 7258),
                            ("compat_priority_isa_pointer_refs", 1756),
                            ("compat_priority_numeric_refs", 29),
                            ("compat_priority_native_ops", 16), ("compat_priority_native_null", 4),
                            ("compat_priority_delegate_base", 2), ("compat_priority_delegate_multi", 5),
                            ("compat_priority_tuple_refs", 51),
                            ("compat_priority_value_refs", 16), ("compat_priority_text_refs", 9),
                            ("compat_priority_memory_refs", 12), ("compat_priority_dynamic_refs", 26),
                            ("compat_priority_exception_refs", 4), ("compat_priority_attribute_refs", 2),
                            ("compat_priority_object_refs", 1), ("compat_priority_binder_refs", 1),
                            ("compat_priority_span_refs", 54), ("compat_priority_search_refs", 2),
                            ("compat_priority_domain_refs", 2), ("compat_priority_base_refs", 2),
                            ("compat_priority_delegate_protected", 13), ("compat_priority_date_refs", 1),
                            ("compat_priority_contract_refs", 1), ("compat_priority_decimal_refs", 5),
                            ("compat_priority_decimal_operator_refs", 9), ("compat_priority_platform_refs", 8)):
            selected = [r for r in rows if r["source"] == name]
            self.assertEqual(len(selected), count)
            with self.assertRaisesRegex(ValueError, "priority claim"):
                ledgers = rows.copy()
                ledgers[rows.index(selected[0])] = dict(selected[0], caller=rows[actual]["caller"])
                classify(ledgers, declarations)
        self.assertEqual(len(cases["MANAGED_CASE"] & cases["REFERENCE_ONLY"]), 1)
        self.assertEqual(len(cases["COMPONENT_CASE"]), 88)
        self.assertEqual(len(cases["COMPONENT_CASE"] & cases["MANAGED_CASE"]), 87)
        self.assertEqual(len(cases["REFERENCE_ONLY"]), 29)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            classify(rows + [rows[0]], declarations)
        with self.assertRaisesRegex(ValueError, "missing suite"):
            classify([r for r in rows if r["source"] != rows[0]["source"]], declarations)
        with self.assertRaisesRegex(ValueError, "suite declaration drift"):
            classify(rows[1:], declarations)
        # Exchanging two sources keeps all counts, subjects and owners intact.
        left = next(i for i, r in enumerate(rows) if r["caller"] == "Dynamic::LeftUnit")
        right = next(i for i, r in enumerate(rows) if r["name"] == "Clone" and
                     r["source"] == "virtual_delegates" and
                     r["type"] == "System.Delegate")
        swapped = deepcopy(rows)
        for field in ("case_task", "source"):
            swapped[left][field], swapped[right][field] = swapped[right][field], swapped[left][field]
        with self.assertRaisesRegex(ValueError, "wrong case operation"):
            classify(swapped, declarations)
        prop = next(i for i, r in enumerate(rows) if r["caller"] == "Dynamic::Unit")
        changed = rows.copy()
        changed[prop] = dict(rows[prop], member_ref="get_Length")
        with self.assertRaisesRegex(ValueError, "case call mismatch"):
            classify(changed, declarations)
        for wrapper, field, value, reason in (
            ("ArrayProbe::EmptyIdentity", "instantiation", "method<Byte>", "array method instantiation"),
            ("ArrayProbe::LastStart", "caller", "ArrayProbe::FindStart", "generic array definition"),
            ("Dynamic::SameInstance", "caller", "Dynamic::SameText", "string overload"),
            ("Dynamic::HasText", "caller", "Dynamic::HasOrdinalChar", "string overload"),
        ):
            index = next(i for i, r in enumerate(rows) if r["caller"] == wrapper)
            with self.subTest(wrapper=wrapper), self.assertRaisesRegex(ValueError, reason):
                changed = rows.copy()
                changed[index] = dict(rows[index], **{field: value})
                classify(changed, declarations)
        fallback = next(i for i, r in enumerate(rows)
                        if r["caller"] == "LinqCases::FirstOrDefault(Int32,Int32)")
        for field, value in (("caller", "LinqCases::FirstOrDefault(Int32)"), ("site", "IL_0006"),
                             ("member_ref", "SingleOrDefault"), ("instantiation", "method<UInt32>")):
            with self.subTest(linq_field=field), self.assertRaisesRegex(ValueError, "LINQ"):
                altered = rows.copy()
                altered[fallback] = dict(rows[fallback], **{field: value})
                classify(altered, declarations)
        for field, value in (("scope", "wrong"), ("task", "TASK-000"),
                             ("signature", "invalid"), ("level", "UNKNOWN")):
            with self.subTest(field=field), self.assertRaises(ValueError):
                classify([{**rows[0], field: value}, *rows[1:]], declarations)

    def test_sdk(self):
        reports = [json.loads((HERE.parent / "typed_sdk" / (n + "-summary.json")).read_bytes())
                   for n in ("installed", "extra", "values")]
        check_sdk(reports)
        packaged = deepcopy(reports)
        for result in (packaged[0], *packaged[1]["suites"].values(), *packaged[2]["suites"].values()):
            result.update(package_sha256="1" * 64, package_inputs_sha256="2" * 64,
                          package_base_commit="3" * 40)
        self.assertEqual(check_sdk(packaged), check_sdk(reports))
        packaged[2]["suites"]["number_exec"]["package_sha256"] = "4" * 64
        with self.assertRaisesRegex(ValueError, "different SDK packages"):
            check_sdk(packaged)
        for mutate in (
            lambda data: data[0].update(accepted=False),
            lambda data: data[0].update(cases=16),
            lambda data: data[0].update(reference_sha256="0" * 64),
            lambda data: data[0].update(baseline_sha256="0" * 64),
            lambda data: data[0].update(package_sha256="1" * 64),
            lambda data: data[0].update(backend="reference"),
            lambda data: data[1]["suites"].pop("statics"),
            lambda data: data[1]["suites"]["statics"].update(returncode=1),
            lambda data: data[1]["suites"]["dynamic_strings"].update(returncode=False),
            lambda data: data[1]["suites"]["typed_handlers"]["fixture_sha256"].pop("fault.dll"),
            lambda data: data[2]["suites"]["number_exec"]["cases"].pop("ledger"),
            lambda data: data[2]["suites"]["struct_exec"]["cases"]["full"].update(returncode=1),
            lambda data: data[2]["installation_sha256"].update({"lib/novaclr.lib": "0" * 64}),
        ):
            changed = deepcopy(reports)
            mutate(changed)
            with self.assertRaises(ValueError):
                check_sdk(changed)

    def test_il(self):
        rows = read_rows(HERE.parent / "typed_decode/coverage.tsv", "\t")
        self.assertEqual(decode_gaps(rows), {})
        probe = [{**rows[0], "decode_status": "5"}, *rows[1:]]
        self.assertEqual(decode_gaps(probe), {rows[0]["opcode"]: int(rows[0]["10.0.14_static"])})
        for changed in (rows[:-1], [rows[1], *rows[1:]],
                        [{**rows[0], "decode_status": "6"}, *rows[1:]],
                        [{**rows[0], "10.0.14_static": "-1"}, *rows[1:]]):
            with self.assertRaises(ValueError):
                decode_gaps(changed)

    def test_zip_consumers(self):
        self.check_consumers("zip-", ("check", "extra", "values", "suites"))

    def test_install_consumers(self):
        self.check_consumers("", ("installed", "extra", "values", "installed-suites"))

    def check_consumers(self, prefix, names):
        reports = [json.loads((HERE.parent / "typed_sdk" / (prefix + n + "-summary.json")).read_bytes())
                   for n in names]
        original, live = reports[0], reports[-1]
        self.assertEqual(check_sdk(reports[:3]), live["installation_sha256"])
        self.assertIs(live["accepted"], True)
        if prefix:
            self.assertRegex(original["package_sha256"], r"^[0-9a-f]{64}$")
        else:
            self.assertIsNone(original["package_sha256"])
        self.assertEqual(live["subject"], original["subject"])
        self.assertEqual(live["backend"], original["backend"])
        self.assertEqual(set(live["suites"]), {
            "block_exec", "boxed_dispatch", "boxing", "calendar_exec", "calli_exec", "fnptr_local",
            "generic_exec", "generic_owner_exec", "generic_static_exec", "instances", "integer",
            "interfaces", "intrinsics",
            "linq_exec", "module_init", "sizeof_exec", "span_slice", "struct_array_exec", "tail_exec",
            "typed_strings", "typedref_exec", "vectors", "volatile_exec",
        })
        for name, suite in live["suites"].items():
            with self.subTest(name=name):
                self.assertIs(suite["accepted"], True)
                self.assertIs(type(suite["returncode"]), int)
                self.assertEqual(suite["returncode"], 0)
                source = {"boxed_dispatch": "struct_exec/consumer.c",
                          "interfaces": "interfaces/constrained_test.c"}.get(name, name + "/consumer.c")
                self.assertEqual(suite["driver_sha256"], digest(HERE.parent / name / "verify.py"))
                self.assertEqual(suite["inputs_sha256"]["host.c"], digest(HERE.parent / source))
                self.assertEqual(suite["options"], ["--constrained"] if name == "interfaces" else [])
                for field in ("host_sha256", "log_sha256"):
                    self.assertRegex(suite[field], r"^[0-9a-f]{64}$")
                for key in ("package_sha256", "package_inputs_sha256", "package_base_commit"):
                    self.assertEqual(suite[key], original[key])
                for key, value in live["installation_sha256"].items():
                    self.assertEqual(suite["inputs_sha256"][key], value)


if __name__ == "__main__":
    unittest.main()
