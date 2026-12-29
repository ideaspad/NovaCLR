"""Negative controls for offline delivery, client output and audit observations."""
import json
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import warnings
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
from assign import digest
import sdk_cross_host as cross
import sdk_distribution as delivery
import sdk_reports
import sdk_sites as sites


class DeliveryTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.kit = Path(temp.name)
        self.folder = self.kit / "expanded"
        files = {}
        for name in sdk_reports.FILES:
            path = self.folder / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())
            files[name] = digest(path)
        manifest = self.folder / "manifest.json"
        manifest.write_text(json.dumps({"format": 3, "sha256": files}), encoding="utf-8")
        self.manifest = digest(manifest)
        shutil.copytree(self.folder, self.kit / "package")
        self.zip = self.kit / "kit.zip"
        self.archive = self.pack()

    def pack(self, names=delivery.FILES, replacement=None):
        with ZipFile(self.zip, "w") as blob:
            for name in names:
                if name in (replacement or {}):
                    blob.writestr(name, replacement[name])
                else:
                    blob.write(self.folder / name, name)
        return digest(self.zip)

    def test_extract_actual_archive(self):
        target = self.kit / "restored"
        expected = delivery.check_files(self.kit, self.manifest, self.archive, target)
        delivery.verify_folder(target, expected)
        with self.assertRaises(FileExistsError):
            delivery.check_files(self.kit, self.manifest, self.archive, target)

    def test_archive_substitution(self):
        with ZipFile(self.zip, "a") as blob:
            blob.comment = b"repacked"
        with self.assertRaisesRegex(ValueError, "ZIP digest"):
            delivery.check_files(self.kit, self.manifest, self.archive)

    def test_manifest_substitution(self):
        with self.assertRaisesRegex(ValueError, "manifest digest"):
            delivery.check_files(self.kit, self.archive, self.archive)

    def test_ordinary_pin(self):
        fake = {"kits": [{"installation_sha256": {"installed": {sdk_reports.LIBRARY: "other"}}}]}
        with patch.object(sdk_reports, "audit", return_value=fake):
            with self.assertRaisesRegex(ValueError, "installation digest"):
                delivery.verify(self.folder, self.kit, "pinned", self.manifest, self.archive)

    def test_drift_in_either_copy(self):
        for folder in ("package", "expanded"):
            target = self.kit / folder / sdk_reports.HEADER
            current = target.read_bytes()
            target.write_bytes(b"other")
            with self.subTest(folder), self.assertRaisesRegex(ValueError, "file mismatch"):
                delivery.check_files(self.kit, self.manifest, self.archive)
            target.write_bytes(current)

    def test_extra_file(self):
        (self.folder / "untracked.dll").write_bytes(b"drift")
        with self.assertRaisesRegex(ValueError, "distribution inventory"):
            delivery.check_files(self.kit, self.manifest, self.archive)

    def test_zip_members_after_repinning_zip(self):
        for names in (delivery.FILES[1:], [*delivery.FILES, "extra"],
                      [*delivery.FILES, delivery.FILES[0]]):
            with self.subTest(names), warnings.catch_warnings():
                warnings.simplefilter("ignore", UserWarning)
                pin = self.pack(names, {"extra": b"extra"})
                with self.assertRaisesRegex(ValueError, "ZIP inventory"):
                    delivery.check_files(self.kit, self.manifest, pin)

    def test_zip_contents_after_repinning_zip(self):
        for name in (sdk_reports.LIBRARY, "manifest.json"):
            data = (self.folder / name).read_bytes()
            for bad in (b"", b"!" + data[1:]):
                with self.subTest(name, length=len(bad)):
                    pin = self.pack(replacement={name: bad})
                    with self.assertRaisesRegex(ValueError, "ZIP (member|length) mismatch"):
                        delivery.check_files(self.kit, self.manifest, pin)


class ObservationTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "stream.tsv"
        self.entry = "Demo::Value"
        self.trace = (self.entry, "IL_0001", "28", "0A000001", self.entry, "06000002")
        self.key = sites.identity(self.trace)
        self.dll, self.core = "a" * 64, "b" * 64
        self.frame = (self.entry, self.dll, self.key[1], self.key[2], self.key[3],
                      self.core, "06000003", "System.Math::Abs")
        self.exit = ("System.Math::Abs", self.key[2], "20000", "06000003", self.entry, self.key[1])

    def store(self, records):
        self.path.write_text("".join("\t".join(r) + "\n" for r in records), encoding="utf-8")

    def test_output_value_omission_duplication_and_order(self):
        rows = ["A\tF\t1\t2\t3\t4\t5", "A\tG\t0\t0\t0\t0\t0"]
        self.path.write_text("\n".join(rows), encoding="ascii")
        cross.check_output(self.path, rows)
        for bad in (rows[:1], rows + rows[:1], rows[::-1], [rows[0], rows[1] + "1"]):
            with self.subTest(bad), self.assertRaises(ValueError):
                cross.check_output(self.path, bad)

    def test_site_operand_change_with_same_count(self):
        self.store([self.trace, self.exit])
        calls, returns = sites.audit_counts(self.path, {self.entry}, {self.trace})
        self.assertEqual((calls[self.trace], returns[self.exit]), (1, 1))
        for index, other in ((1, "IL_0002"), (2, "6F"), (3, "0A000002"), (5, "06000003")):
            changed = list(self.trace)
            changed[index] = other
            self.store([changed, self.exit])
            with self.subTest(index), self.assertRaisesRegex(ValueError, "call site"):
                sites.audit_counts(self.path, {self.entry}, {self.trace})

    def direct(self, events, *, hits=1, returns=None):
        self.store(events)
        return sites.direct_events(self.path, {self.entry}, self.dll, self.core, {self.key: hits},
                                   {self.exit: 1} if returns is None else returns)

    def test_linked_typed_scalar_and_unwind(self):
        start, end = (*self.frame, "enter"), (*self.frame, "return")
        for records in ([start, end], [self.frame]):
            events, targets = self.direct(records)
            self.assertEqual(sum(events[self.key].values()), len(records))
            self.assertEqual(targets[self.key], self.frame[-2:])
        unwind = (*self.exit[:2], "20001", *self.exit[3:])
        fault = (self.entry, self.core, self.frame[6], "IL_0002", "00000000",
                 self.core, self.frame[6], self.frame[7], "throw")
        self.direct([start, fault, (*self.frame, "unwind")], returns={unwind: 1})
        with self.assertRaisesRegex(ValueError, "propagating throw"):
            self.direct([start, (*self.frame, "unwind")], returns={unwind: 1})

    def test_linked_mismatch(self):
        start, end = (*self.frame, "enter"), (*self.frame, "return")
        missing = (*self.frame[:4], "0A999999", *self.frame[5:], "enter")
        wrong = (self.entry, "c" * 64, *start[2:])
        for events in ([start], [end, start], [wrong, end], [start, self.frame], [missing, end]):
            with self.subTest(events), self.assertRaises(ValueError):
                self.direct(events)
        with self.assertRaisesRegex(ValueError, "count"):
            self.direct([start, end], hits=2)
        with self.assertRaisesRegex(ValueError, "returns"):
            self.direct([start, end], returns={})


if __name__ == "__main__":
    unittest.main()
