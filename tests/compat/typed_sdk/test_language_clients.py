"""Check version and evidence rejection independently of any installed native library."""

import argparse
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest

import language_clients as clients


class LanguageClientTests(unittest.TestCase):
    diagnostic = (b"invoke: row=2 0x06000003 IL_0002: System.DivideByZeroException "
                  b"[Orders.dll!Shop.Invoice.Share]\r\n")
    result = b"Earlier\tV1\t0\t-2\t-20\t-2147483648\t2147483628\r\n"

    def test_observed_failure_and_following_values_are_from_the_client(self):
        actual = clients.observed(self.diagnostic + self.result)
        self.assertEqual(actual, ["row=2 System.DivideByZeroException",
                                  self.result.decode("ascii").strip()])
        other = self.diagnostic.replace(b"row=2", b"row=1").replace(
            b"DivideByZeroException", b"OverflowException")
        self.assertEqual(clients.observed(other)[0], "row=1 System.OverflowException")

    def test_missing_or_ambiguous_failure_location_is_rejected(self):
        for old, new in ((b"row=2", b""), (b"row=2", b"row=1 row=2"),
                         (b"IL_0002", b"unknown"), (b"System.", b""),
                         (b"Orders.dll", b"Other.dll"), (b"Share]", b"ShareLater]")):
            with self.subTest(change=(old, new)), self.assertRaises(ValueError):
                clients.observed(self.diagnostic.replace(old, new) + self.result)
        with self.assertRaises(ValueError):
            clients.observed(b"")

    def test_independent_report_pin_cannot_be_omitted_or_shortened(self):
        self.assertEqual(clients.sha256_arg("AB" * 32), "ab" * 32)
        for value in ("", "f" * 63, "f" * 65, "g" * 64, "ab" * 32 + "\n"):
            with self.subTest(value=value), self.assertRaises(argparse.ArgumentTypeError):
                clients.sha256_arg(value)

    def test_rehashed_early_input_still_requires_exact_sdk_and_controls(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for version, codes in (("10.0.402", clients.DOWNGRADES), (clients.SDK, {})):
                with self.subTest(version=version):
                    data = clients.sdk.encode({"sdk": version, "downgrades": codes})
                    (root / "summary.json").write_bytes(data)
                    args = SimpleNamespace(early=root, early_sha256=clients.sdk.digest(data))
                    with self.assertRaisesRegex(ValueError, "early SDK"):
                        clients.references(args)

    def test_changed_summary_is_rejected_before_json_parsing(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "summary.json"
            before = b'{"accepted":true}'
            pin = clients.sdk.digest(before)
            path.write_bytes(before)
            self.assertEqual(clients.pinned_json(path, pin), {"accepted": True})
            path.write_bytes(b"truncated")
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                clients.pinned_json(path, pin)

    def test_reused_directory_rejects_new_files_and_stale_assemblies(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            image = root / "Earlier.dll"
            image.write_bytes(b"fixture")
            pins = {image.name: clients.sdk.digest(b"fixture")}
            clients.check_copies(root, pins)
            image.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "changed copy"):
                clients.check_copies(root, pins)
            image.write_bytes(b"fixture")
            (root / "early.tsv").write_bytes(b"should not be copied")
            with self.assertRaisesRegex(ValueError, "unexpected client files"):
                clients.check_copies(root, pins)


if __name__ == "__main__":
    unittest.main()
