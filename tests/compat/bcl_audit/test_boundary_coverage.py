"""Exercise the bcl-signed probe lock from the repository root, without running a VM."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest

from verify_boundaries import (COVERAGE, CURRENT_PROBES, PROBE_FILES, SIGNED, check_coverage,
                               check_delegate_refresh, probe_digest)
from assign import digest
import delegate_refs
import evidence
import priority
import srm

FROZEN = SIGNED / "delegate-refs.json"


def signed_file(leaf):
    return (COVERAGE if leaf.endswith(".csv") else SIGNED) / leaf


class BoundaryCoverageTests(unittest.TestCase):
    def test_signed_manifest_and_current_delegate_bindings(self):
        current = check_coverage(None, 7)
        records = evidence.traced_sites(current)
        prefix = "probes/coverage-stage/"
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp)
            # Recreate the exact directory accepted by --coverage from checked-in bytes.
            for line in FROZEN.with_name("inputs.sha256").read_text(encoding="utf-8").splitlines():
                expected, _, name = line.partition("  ")
                if not name.startswith(prefix):
                    continue
                leaf = name.removeprefix(prefix)
                self.assertEqual(Path(leaf).name, leaf)
                self.assertFalse((archive / leaf).exists(), leaf)
                source = signed_file(leaf)
                self.assertEqual(digest(source), expected, leaf)
                shutil.copyfile(source, archive / leaf)
            self.assertEqual(len(list(archive.iterdir())), 8)
            checked = check_coverage(archive, 7)
            signed = json.loads((checked / FROZEN.name).read_bytes())
            for mode, sites in signed["sites"].items():
                with self.subTest(mode=mode):
                    delegate_refs.verify_sites(mode, sites, signed["tokens"], signed["trace"])
                    self.assertEqual(priority.bindings(sites), records["delegate_" + mode])
            # An authenticated historical capture still cannot stand in for live sources.
            with self.assertRaisesRegex(ValueError, "delegate input drift"):
                delegate_refs.archived(checked / FROZEN.name)

    def test_default_and_explicit_archives(self):
        self.assertEqual(check_coverage(None, 7), COVERAGE)
        with self.assertRaisesRegex(ValueError, "wrong coverage batch"):
            check_coverage(None, 6)
        # Supplying a directory must never substitute the default frozen delegate.
        with self.assertRaisesRegex(ValueError, "wrong coverage batch"):
            check_coverage(COVERAGE, 7)

        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in ("explicit-refs.json", "isa-pointer-refs.json", "isa-refs.json",
                         "numeric-refs.json", "priority-sites.csv", "priority-summary.json", "span-refs.json"):
                shutil.copyfile(signed_file(name), folder / name)
            with self.assertRaisesRegex(ValueError, "incomplete coverage batch"):
                check_coverage(folder, 7)
            delegate = folder / "delegate-refs.json"
            shutil.copyfile(COVERAGE / delegate.name, delegate)
            with self.assertRaisesRegex(ValueError, "wrong coverage batch"):
                check_coverage(folder, 7)
            shutil.copyfile(FROZEN, delegate)
            self.assertEqual(check_coverage(folder, 7), folder)
            with self.assertRaisesRegex(ValueError, "wrong coverage batch"):
                check_coverage(folder, 6)
            original = delegate.read_bytes()
            delegate.write_bytes(original + b"\n")
            with self.assertRaisesRegex(ValueError, "wrong coverage batch"):
                check_coverage(folder, 7)
            delegate.write_bytes(original)
            self.assertEqual(check_coverage(folder, 7), folder)

    def test_rebuilt_batch_uses_new_hosts_and_preserves_target_bindings(self):
        current = {name: COVERAGE / name for name in PROBE_FILES}
        self.assertEqual(probe_digest(current), CURRENT_PROBES)
        old = json.loads(signed_file("priority-summary.json").read_bytes())
        new, _ = priority.archived(COVERAGE)
        for host in ("native_sha256", "plain_sha256"):
            self.assertNotEqual(old.pop(host), new.pop(host))
        self.assertEqual(old, new)
        signed = signed_file("explicit-refs.json")
        with self.assertRaisesRegex(ValueError, "explicit fixture drift"):
            srm.archived(signed)
        historical = json.loads(signed.read_bytes())["suites"]
        actual = srm.archived()
        self.assertEqual(actual.keys(), historical.keys())
        for suite, record in actual.items():
            with self.subTest(suite=suite):
                previous = historical[suite]
                self.assertEqual(record["sites"], previous["sites"])
                self.assertEqual(record.get("target", record["raw"]), previous.get("target", previous["raw"]))
        mixed = dict(current)
        for name in PROBE_FILES:
            if name.endswith(".json"):
                mixed[name] = signed_file(name)
                self.assertNotEqual(probe_digest(mixed), CURRENT_PROBES)
                mixed[name] = current[name]

    def test_live_source_and_host_are_checked_separately(self):
        live = COVERAGE / "delegate-refs.json"
        check_delegate_refresh(live, FROZEN)
        with tempfile.TemporaryDirectory() as tmp:
            candidate = Path(tmp) / live.name
            for field in ("fixture", "consumer", "native", "plain", "raw"):
                data = json.loads(live.read_bytes())
                with self.subTest(field=field):
                    if field in data["inputs"]:
                        data["inputs"][field] = "a" * 64
                        expected = "delegate input drift"
                    else:
                        data[field] = "a" * 64
                        expected = "delegate trace drift" if field == "raw" else "different delegate capture"
                    candidate.write_text(json.dumps(data), encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, expected):
                        check_delegate_refresh(candidate, FROZEN)


if __name__ == "__main__":
    unittest.main()
