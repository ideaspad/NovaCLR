"""Offline controls for the join between independently verified SDK reports."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import sdk_consumers as consumers
from sdk_reports import HEADER, LIBRARY


def samples():
    package = {"package_base_commit": "c" * 40, "package_sha256": "d" * 64,
               "package_inputs_sha256": "e" * 64}
    origins = {"install": {HEADER: "a" * 64, LIBRARY: "1" * 64},
               "zip": {HEADER: "a" * 64, LIBRARY: "2" * 64}}
    installs = {label: deepcopy(origins[short]) for short, label in consumers.ORIGINS.items()}
    delivery = {"archive_sha256": "b" * 64, "consumers": {
        "version": "test.fixture", "package": package, "installation_sha256": installs}}
    priority = {"delivery": delivery, "client_sha256": "3" * 64, "sdk_clients": {}}
    app = {"archive_sha256": "b" * 64, "origins": origins, "package_version": "test.fixture",
           "manifest_sha256": "d" * 64, "package_inputs_sha256": "e" * 64,
           "package_base_commit": "c" * 40, "clients": {}}
    for short, label in consumers.ORIGINS.items():
        for language in consumers.LANGUAGES:
            cpp = language == "cpp17"
            file = "host.cpp" if cpp else "host.c"
            fields = {key: val if short == "zip" else None for key, val in package.items()}
            fields["compiler_flags"] = ["/std:c++17" if cpp else "/std:c11", "/WX", file]
            priority["sdk_clients"][label + "-" + language] = {
                **deepcopy(fields), "inputs_sha256": {**origins[short], file: "3" * 64},
                "imports": ["kernel32.dll"], "scalar_sha256": "4" * 64, "batch_sha256": "4" * 64}
            app["clients"][short + "-" + language] = {
                **fields, "stdout_sha256": "5" * 64, "diagnostics_sha256": "6" * 64}
    return priority, app


class ConsumerJoinTests(unittest.TestCase):
    def test_accept_distinct_libraries(self):
        stats = consumers.validate_clients(*samples())
        self.assertEqual(stats["priority_results"], "4" * 64)
        self.assertEqual(stats["berth_results"], "5" * 64)

    def test_reject_changed_origin(self):
        for field in ("archive_sha256", "package_version", "manifest_sha256", "package_inputs_sha256",
                      "package_base_commit"):
            priority, app = samples()
            app[field] = "9" * 64
            with self.subTest(field), self.assertRaisesRegex(ValueError, "different packages"):
                consumers.validate_clients(priority, app)

    def test_reject_swapped_library_and_header(self):
        for group in ("install", "zip"):
            for name in (HEADER, LIBRARY):
                priority, app = samples()
                app["origins"][group][name] = "9" * 64
                with self.subTest(group, name=name), self.assertRaisesRegex(ValueError, "different libraries"):
                    consumers.validate_clients(priority, app)

    def test_reject_priority_client_changes(self):
        for change in (lambda c: c["compiler_flags"].remove("/WX"), lambda c: c.update(imports=[]),
                       lambda c: c.update(imports=["kernel32.dll", "unknown.dll"]),
                       lambda c: c["inputs_sha256"].update({LIBRARY: "9" * 64}),
                       lambda c: c.update(package_inputs_sha256="9" * 64),
                       lambda c: c.update(package_sha256="9" * 64),
                       lambda c: c.update(package_base_commit="9" * 40),
                       lambda c: c.update(batch_sha256="9" * 64)):
            priority, app = samples()
            change(priority["sdk_clients"]["zip-check-cpp17"])
            with self.assertRaises(ValueError):
                consumers.validate_clients(priority, app)

    def test_reject_missing_language(self):
        priority, app = samples()
        priority["sdk_clients"].pop("installed-cpp17")
        with self.assertRaisesRegex(ValueError, "four Priority"):
            consumers.validate_clients(priority, app)

    def test_reject_different_app_outputs(self):
        for field in ("stdout_sha256", "diagnostics_sha256"):
            priority, app = samples()
            app["clients"]["install-c11"][field] = "9" * 64
            with self.subTest(field), self.assertRaisesRegex(ValueError, "inconsistent berth"):
                consumers.validate_clients(priority, app)

    def test_reject_same_artifact_twice(self):
        item = samples()[1]
        with self.assertRaisesRegex(ValueError, "duplicate"):
            consumers.combine([({}, item), ({}, deepcopy(item))])

    def test_shared_cases_are_counted_once(self):
        left = samples()[1]
        right = {**left, "archive_sha256": "f" * 64}
        result = consumers.combine([({"methods": 143}, left), ({"methods": 143}, right)])
        self.assertEqual(result["shared"]["methods"], 143)
        self.assertEqual(len(result["deliveries"]), 2)
        self.assertEqual(result["third_party_products"], [])
        self.assertIsNone(result["release_approval"])

    def test_reject_different_reference_or_evidence_type(self):
        left = samples()[1]
        right = {**left, "archive_sha256": "f" * 64}
        for altered in ({"fixture": "other", "n": 1}, {"fixture": "first", "n": True}):
            with self.subTest(altered), self.assertRaisesRegex(ValueError, "differ across"):
                consumers.combine([({"fixture": "first", "n": 1}, left), (altered, right)])


if __name__ == "__main__":
    unittest.main()
