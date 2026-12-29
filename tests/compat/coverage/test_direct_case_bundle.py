"""Offline behavior tests for portable direct-case archives."""

from argparse import Namespace
from collections import Counter
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import direct_case_bundle as bundle


class BundleControls(unittest.TestCase):
    def test_swapped_declarations_are_not_equal_totals(self):
        old = Counter([("Calendar", "GetYear"), ("Calendar", "GetYear")])
        new = Counter([("Calendar", "GetYear"), ("GregorianCalendar", "GetYear")])
        self.assertEqual(bundle.directions(old, new), {
            "removed": [("Calendar", "GetYear")], "added": [("GregorianCalendar", "GetYear")]})
        self.assertEqual(bundle.directions(new, old)["added"], [("Calendar", "GetYear")])

    def test_skipped_host_is_not_a_completed_run(self):
        case = {"folder": "case-0000", "status": "failed", "reason": "compile failure"}
        self.assertEqual(bundle.state(case, {"files_sha256": {}})["state"], "not-run")
        files = {"case-0000/priority/" + name + ".exit.json": "pin" for name in bundle.STEPS}
        self.assertEqual(bundle.state(case, {"files_sha256": files})["state"], "failed")
        del files["case-0000/priority/traced.exit.json"]
        self.assertEqual(bundle.state(case, {"files_sha256": files})["missing_steps"], ["traced"])

    def test_unchanged_failure_stays_visible(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            batch = {"files_sha256": {"case-0000/priority/" + cmd + ".exit.json": "pin"
                                      for cmd in bundle.STEPS},
                     "cases": [{"folder": "case-0000", "status": "failed", "source": "Bad.cs",
                                "source_sha256": "source", "reason": "host failure"}]}
            bundle.dc.save_json(root / "summary.json", batch)
            for folder in (root / "original/union", root / "current"):
                folder.mkdir(parents=True)
                for name in ("locations", "witnesses", "candidates"):
                    (folder / (name + ".csv")).write_text("header\n", encoding="utf-8")
            result = bundle.compare(root, [(root, "pin")], [(root, "pin")])
            self.assertTrue(result["same_observations"])
            self.assertFalse(result["all_passed"])

    def test_wrong_zip_pin_is_rejected_before_unpacking(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            archive = root / "bundle.zip"
            archive.write_bytes(b"modified")
            with self.assertRaisesRegex(ValueError, "bundle digest"):
                bundle.unpack(archive, "0" * 64, root / "opened")
            self.assertFalse((root / "opened").exists())

    def test_duplicate_or_nested_escape_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            for i, files in enumerate((["case.cs", "CASE.CS"], ["../wrong.cs"], ["C:/outside"])):
                archive = root / f"archive-{i}.zip"
                with zipfile.ZipFile(archive, "x") as output:
                    for name in files:
                        bundle.put(output, name, b"placeholder")
                with self.assertRaisesRegex(ValueError, "duplicate file|invalid archive path"):
                    bundle.unpack(archive, bundle.digest(archive), root / f"opened-{i}")
            self.assertFalse((root / "wrong.cs").exists())


    def test_framework_only_change_is_visible(self):
        with tempfile.TemporaryDirectory() as tmp:
            left, right = Path(tmp) / "left", Path(tmp) / "right"
            case = {"folder": "case-0000", "source": "Case.cs", "source_sha256": "same", "status": "passed"}
            for folder in (left, right):
                folder.mkdir()
                files = {"case-0000/priority/framework.tsv": folder.name}
                bundle.dc.save_json(folder / "summary.json", {"files_sha256": files, "cases": [case]})
            change, = bundle.case_changes([(left, "before")], [(right, "after")])
            self.assertEqual(change["changed_outputs"], ["framework.tsv"])


class RerunControls(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.folder = self.root / "archived"
        self.local = self.root / "local"
        self.local.mkdir()
        self.args = Namespace(compare_hosts=False, recompile=False, reader=self.local / "reader.dll",
                              dotnet=self.local / "dotnet.exe", native=self.local / "native.exe",
                              plain=self.local / "plain.exe")
        self.consumer = bundle.digest(bundle.dc.priority.FIXTURE / "consumer.c")
        self.inputs = {"consumer": self.consumer}
        for name, path in (("SRM", self.args.reader), ("traced", self.args.native), ("plain", self.args.plain)):
            path.write_bytes(name.encode())
            self.inputs[name] = bundle.digest(path)
        self.cases = [{"source": "Z:/foreign/Case.cs", "folder": "case-0000", "status": "passed"}]

    def rerun(self, images=(), **changes):
        record = {"inputs_sha256": self.inputs, "cases": self.cases}
        out = self.root / ("run-" + str(len(list(self.root.iterdir()))))

        def capture(options):
            self.assertEqual(options.cases, [self.folder / "case-0000/priority/Case.cs"])
            self.assertEqual(options.implementation,
                             [(p.name, self.inputs[p.name]) for p in images[len(bundle.dc.ASSEMBLIES):]])
            self.assertEqual(options.reuse_fixtures, [] if self.args.recompile else [(self.folder, "pin")])
            for name in ("reader", "dotnet", "native", "plain"):
                self.assertEqual(getattr(options, name), getattr(self.args, name))
            out.mkdir()
            updated = {**self.inputs, "consumer": self.consumer, **changes}
            bundle.dc.save_json(out / "summary.json", {**record, "inputs_sha256": updated})
            return 0

        with mock.patch.object(bundle.union, "read_batch", return_value=record), \
                mock.patch.object(bundle.union, "local_images", return_value=images) as verified, \
                mock.patch.object(bundle.dc, "run", side_effect=capture):
            path, pin = bundle.rerun(self.args, (self.folder, "pin"), out)
            verified.assert_any_call(self.folder, record, self.args.dotnet, replay=True)
            self.assertEqual(pin, bundle.digest(path / "summary.json"))
            return bundle.union.read_json(path / "summary.json")["inputs_sha256"]

    def test_recorded_order_reaches_local_runner_with_digest_checks(self):
        images = tuple(self.local / name for name in (*bundle.dc.ASSEMBLIES, "Zeta.dll", "Alpha.dll"))
        self.inputs.update({p.name: str(i) * 64 for i, p in enumerate(sorted(images))})
        self.assertEqual(self.rerun(images), self.inputs)
        self.args.recompile = True
        self.args.compare_hosts = True
        self.rerun(images, traced="new-traced", plain="new-plain")
        for changes in ({"Alpha.dll": "changed"}, {"SRM": "other"}, {"Another.dll": "new"}):
            with self.assertRaisesRegex(ValueError, "changed replay input"):
                self.rerun(images, **changes)

    def test_six_column_rerun_records_current_consumer_only(self):
        self.inputs["consumer"] = bundle.union.LEGACY_CONSUMER
        self.assertEqual(self.rerun()["consumer"], self.consumer)
        self.assertEqual(self.inputs["consumer"], bundle.union.LEGACY_CONSUMER)
        with self.assertRaisesRegex(ValueError, "changed replay inputs"):
            self.rerun(consumer=bundle.union.LEGACY_CONSUMER)
        self.args.native.write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "different hosts"):
            self.rerun()


if __name__ == "__main__":
    unittest.main()
