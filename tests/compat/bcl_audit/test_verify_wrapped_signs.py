"""Negative tests for matched frozen host pairs and signature deltas."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from verify_wrapped_signs import compare_signatures, digest, inventory


class PairedSignTests(unittest.TestCase):
    def setUp(self):
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.manifest = self.root / "ready.txt"
        self.paths = [self.root / file for file in
                      ("priority_plain.exe", "bcl_audit_host.exe", "bcl_core_signature.exe", "novaclr.lib")]
        self.rows = []
        for path in self.paths:
            path.write_bytes(path.name.encode("ascii"))
            self.rows.append(f"Path : {path}\nHash : {digest(path).upper()}\n\n")
        self.manifest.write_text("".join(self.rows), encoding="utf-8-sig")

    def test_frozen_hashes(self):
        self.assertEqual(set(inventory(self.root)), {*self.paths, self.manifest})
        self.paths[0].write_bytes(self.paths[1].read_bytes())
        with self.assertRaisesRegex(ValueError, "wrong frozen host"):
            inventory(self.root)

    def test_missing_duplicate_and_mixed_roots(self):
        mixed = [*self.rows[:-1], self.rows[-1].replace(str(self.root), str(self.root / "other"))]
        for bad in (self.rows[:-1], self.rows + [self.rows[-1]], self.rows[:-1] + [self.rows[0]],
                    mixed, self.rows + ["unexpected\n"]):
            with self.subTest(bad=bad):
                self.manifest.write_text("".join(bad), encoding="ascii")
                with self.assertRaises(ValueError):
                    inventory(self.root)

    def test_delta_keeps_older_mutations(self):
        old = (232, ["PASS existing"], ["REJECT original"])
        new = (234, old[1] + [
            "PASS System.Half::Sign 100668700",
            "PASS System.Runtime.InteropServices.NFloat::Sign 100695533",
            "PASS System.Half::IsNaN 100668546",
            "PASS System.Half::IsNegative 100668548",
            "PASS System.Half::IsZero 100668553"],
            old[2] + [
            "REJECT wrong Half TypeDef", "REJECT wrong NFloat TypeDef",
            "REJECT wrong Half Sign result", "REJECT widened Half.IsZero access",
            "REJECT synchronized Half.IsNaN", "REJECT wrong NFloat layout"])
        with redirect_stdout(StringIO()):
            compare_signatures(old, new)
        for bad in ((233, *new[1:]), (234, new[1][1:], new[2]), (234, new[1], new[2][1:]),
                    (234, new[1][:-1] + [new[1][1]], new[2]), (234, new[1], new[2][:-1])):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                compare_signatures(old, bad)


if __name__ == "__main__":
    unittest.main()
