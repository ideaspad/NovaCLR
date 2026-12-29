"""TASK-049. Isolated report mutations and CLI checks. No compilation or VM."""
from contextlib import redirect_stderr, redirect_stdout
from copy import deepcopy
from io import StringIO
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools/compat/coverage"))
import sdk_reports as sdk


SOURCE = sdk.TESTS.parents[1]
ARCHIVE = sdk.TESTS / "typed_sdk"


def write_set(root, reports, raw=False):
    root.mkdir()
    for name, report in reports.items():
        path = root / name / "summary.json" if raw else root / (name + "-summary.json")
        path.parent.mkdir(exist_ok=True)
        path.write_text(json.dumps(report), encoding="utf-8")


def replace_library(reports, names, value):
    for name in names:
        report = reports[name]
        if "installation_sha256" in report:
            report["installation_sha256"][sdk.LIBRARY] = value
        for consumer in report.get("suites", {"language": report}).values():
            consumer["inputs_sha256"][sdk.LIBRARY] = value


class SdkReportsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.reports, cls.hashes = sdk.load_reports(ARCHIVE)

    def test_archive_and_independently_relinked_build(self):
        with TemporaryDirectory() as temp:
            root = Path(temp) / "other"
            data = deepcopy(self.reports)
            replace_library(data, sdk.INSTALL, "a" * 64)
            replace_library(data, sdk.EXPANDED, "b" * 64)
            for name in ("extra", "zip-extra"):
                data[name]["fixtures_sha256"] = "c" * 64
            write_set(root, data, raw=True)
            summary = sdk.audit([(SOURCE, ARCHIVE), (SOURCE, root)])
            before, after = summary["kits"]
            self.assertIsNone(summary["release_approval"])
            self.assertFalse(summary["artifacts_checked"])
            self.assertEqual(before["reports_sha256"], self.hashes)
            self.assertEqual(len(self.hashes), 8)
            self.assertEqual(after["installation_sha256"]["installed"][sdk.LIBRARY], "a" * 64)
            self.assertEqual(after["installation_sha256"]["zip-check"][sdk.LIBRARY], "b" * 64)
            self.assertEqual(before["per_installation"], {"language_cases": 17, "extra_suites": 3,
                                                          "value_suites": 4, "live_suites": 23})
            with self.assertRaisesRegex(ValueError, "oracle"):
                sdk.audit([(SOURCE, root)], artifacts=True)

    def test_either_library_can_be_identical_but_never_mixed_within_group(self):
        data = deepcopy(self.reports)
        for names in (sdk.INSTALL, sdk.EXPANDED):
            replace_library(data, names, "c" * 64)
        sdk.check_pair(SOURCE, data)
        for name in sdk.INSTALL + sdk.EXPANDED:
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "installation"):
                changed = deepcopy(data)
                replace_library(changed, (name,), "e" * 64)
                sdk.check_pair(SOURCE, changed)

    def test_group_must_retain_its_own_provenance(self):
        data = deepcopy(self.reports)
        for left, right in zip(sdk.INSTALL, sdk.EXPANDED):
            data[left], data[right] = data[right], data[left]
        with self.assertRaisesRegex(ValueError, "package origin"):
            sdk.check_pair(SOURCE, data)
        for field in sdk.PROVENANCE:
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "package"):
                data = deepcopy(self.reports)
                data["zip-suites"]["suites"]["boxing"][field] = None
                sdk.check_pair(SOURCE, data)

    def test_dynamic_strings_requires_matching_framework_inputs(self):
        extra, values = deepcopy(self.reports["extra"]), self.reports["values"]
        sdk.check_fixtures(extra, values)
        client = extra["suites"]["dynamic_strings"]
        client["inputs_sha256"]["host.c"] = sdk.digest(sdk.TESTS / "dynamic_strings/consumer.c")
        client["fixture_sha256"].update(sdk.STRING_IMAGES)
        sdk.check_fixtures(extra, values)
        for image in sdk.STRING_IMAGES:
            for remove in (False, True):
                changed = deepcopy(extra)
                inputs = changed["suites"]["dynamic_strings"]["fixture_sha256"]
                if remove:
                    del inputs[image]
                else:
                    inputs[image] = "0" * 64
                with self.subTest(image=image, remove=remove), self.assertRaisesRegex(ValueError, "string image"):
                    sdk.check_fixtures(changed, values)
        client["inputs_sha256"]["host.c"] = sdk.ARCHIVED_STRING_HOST
        with self.assertRaisesRegex(ValueError, "archived string"):
            sdk.check_fixtures(extra, values)

    def test_missing_or_stale_live_consumers(self):
        for name in ("installed-suites", "zip-suites"):
            for field, value in (
                ("accepted", 1), ("returncode", False), ("returncode", 1), ("options", []),
                ("driver_sha256", "a" * 64), ("host_sha256", None), ("log_sha256", "bad"),
                ("compiler_flags", []),
            ):
                with self.subTest(name=name, field=field, value=value), self.assertRaises(ValueError):
                    data = deepcopy(self.reports)
                    data[name]["suites"]["interfaces"][field] = value
                    sdk.check_pair(SOURCE, data)
            data = deepcopy(self.reports)
            data[name]["suites"].pop("boxed_dispatch")
            with self.assertRaisesRegex(ValueError, "inventory"):
                sdk.check_pair(SOURCE, data)

    def test_input_drift_even_when_both_reports_agree(self):
        for names, suite in ((("installed", "zip-check"), None), (("extra", "zip-extra"), "statics"),
                             (("values", "zip-values"), "array_ops"),
                             (("installed-suites", "zip-suites"), "boxed_dispatch")):
            with self.subTest(suite=suite), self.assertRaisesRegex(ValueError, "consumer"):
                data = deepcopy(self.reports)
                for name in names:
                    row = data[name]["suites"][suite] if suite else data[name]
                    row["inputs_sha256"]["host.c"] = "d" * 64
                sdk.check_pair(SOURCE, data)

    def test_report_failures_and_paired_fixture_drift(self):
        for mutate in (
            lambda d: d["installed"].update(cases=17.0),
            lambda d: d["installed"].update(image_sha256="a" * 64),
            lambda d: d["zip-check"].update(cases_sha256="a" * 64),
            lambda d: d["zip-suites"].update(backend="reference"),
            lambda d: d["zip-values"].update(fixture_sdk="10.0.999"),
            lambda d: d["zip-extra"].update(verifier_git_head="f" * 40),
            lambda d: d["zip-values"].update(toolchain={}),
            lambda d: d["zip-values"].update(fixtures_sha256="a" * 64),
            lambda d: d["extra"]["suites"]["statics"]["fixture_sha256"].pop("direct.txt"),
            lambda d: d["extra"]["suites"]["dynamic_strings"]["fixture_sha256"].update({"rows.txt": "a" * 64}),
            lambda d: d["values"]["suites"]["number_exec"]["cases"]["finite"].update(stdout=["wrong"]),
            lambda d: d["values"]["suites"]["number_exec"]["cases"]["ledger"]["inputs"].update(
                {"Numbers.dll": "f" * 64}),
            lambda d: d["values"]["suites"]["number_exec"]["cases"]["numbers"].update(host_sha256="a" * 64),
            lambda d: d["zip-values"]["suites"]["struct_exec"]["cases"]["full"]["inputs"].pop("rows.txt"),
            lambda d: d["zip-values"]["suites"]["struct_exec"]["cases"]["full"]["inputs"].update(
                {"StructExec.dll": "c" * 64}),
        ):
            data = deepcopy(self.reports)
            mutate(data)
            with self.subTest(mutation=mutate.__code__.co_firstlineno), self.assertRaises(ValueError):
                sdk.check_pair(SOURCE, data)

    def test_cli_rejects_incomplete_second_set_without_partial_success(self):
        with TemporaryDirectory() as temp:
            bad = Path(temp) / "incomplete"
            write_set(bad, self.reports)
            path = bad / "zip-values-summary.json"
            path.unlink()
            out, err = StringIO(), StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                status = sdk.main(["--kit", str(SOURCE), str(ARCHIVE), "--kit", str(SOURCE), str(bad)])
            self.assertEqual(status, 1)
            self.assertEqual(out.getvalue(), "")
            self.assertIn("group 2 (incomplete): zip-values", err.getvalue())
            path.write_text('{"accepted":false,"accepted":true}', encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "duplicate JSON key"):
                sdk.audit([(SOURCE, bad)])
            (bad / "installed").mkdir()
            (bad / "installed/summary.json").write_text("{}", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "mixed report layouts"):
                sdk.audit([(SOURCE, bad)])

    def test_saved_audit_detects_changed_report_bytes(self):
        with TemporaryDirectory() as temp:
            root = Path(temp) / "reports"
            write_set(root, self.reports)
            args = ["--kit", str(SOURCE), str(root)]
            saved = Path(temp) / "saved.json"
            first = StringIO()
            with redirect_stdout(first):
                self.assertEqual(sdk.main(args), 0)
            saved.write_text(first.getvalue(), encoding="utf-8")
            args.extend(["--expect", str(saved)])
            with redirect_stdout(StringIO()):
                self.assertEqual(sdk.main(args), 0)
            # The evidence still parses identically. Its original bytes changed.
            path = root / "values-summary.json"
            path.write_bytes(path.read_bytes() + b"\n")
            out, err = StringIO(), StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                self.assertEqual(sdk.main(args), 1)
            self.assertEqual(out.getvalue(), "")
            self.assertIn("saved audit mismatch", err.getvalue())

    def test_read_only_package_digest_matches_snapshot_writer(self):
        # The packager also writes a copy. Exercise it only in a tiny synthetic
        # source tree, with the real implementation imported from the checkout.
        with TemporaryDirectory() as temp:
            source = Path(temp).resolve() / "source"
            writer = sdk.local_sdk
            files = ["CMakeLists.txt", "cmake/NovaCLRConfig.cmake", "docs/contracts/novaclr.h",
                     "tools/sdk/local_sdk.py", "tests/scalar/scalar_consumer.c",
                     "tests/scalar/batch_consumer.c", "LICENSE", "THIRD_PARTY_NOTICES.txt",
                     "docs/examples/Probe/Program.cs", "docs/examples/Probe/Probe.csproj",
                     "src/file.cpp", "src/sub/table.inc", "src/sub/file.h", "src/file.hpp"]
            for name in files:
                path = source / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(name.encode())
            with patch.object(writer, "ROOT", source), patch.object(
                    writer, "__file__", str(source / "tools/sdk/local_sdk.py")):
                expected = writer.snapshot(Path(temp) / "package-source")
            self.assertEqual(sdk.package_inputs(source), expected)
            (source / "src/unrelated.log").write_bytes(b"not packaged")
            self.assertEqual(sdk.package_inputs(source), expected)
            (source / "src/sub/table.inc").write_bytes(b"changed")
            self.assertNotEqual(sdk.package_inputs(source), expected)


if __name__ == "__main__":
    unittest.main()
