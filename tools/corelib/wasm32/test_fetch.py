"""Offline tests for the pinned package reader. No network or .NET SDK required."""

import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import warnings
import zipfile

import fetch


class FetchTest(unittest.TestCase):
    def test_offline_cache_miss_and_corrupt_cache_preserve_destination(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(fetch, "urlopen") as network:
            cache = Path(directory)
            output = cache / "output.dll"
            output.write_bytes(b"keep")
            with self.assertRaises(FileNotFoundError):
                fetch.fetch(cache, output, True)
            (cache / fetch.FILENAME).write_bytes(b"bad package")
            with self.assertRaises(ValueError):
                fetch.fetch(cache, output, False)
            self.assertEqual(output.read_bytes(), b"keep")
            network.assert_not_called()

    def test_source_tree_paths_never_trigger_download(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(fetch, "urlopen") as network:
            cache = Path(directory)
            with self.assertRaises(ValueError):
                fetch.fetch(cache, fetch.ROOT / "bad.dll", False)
            with self.assertRaises(ValueError):
                fetch.fetch(fetch.ROOT, cache / "bad.dll", False)
            network.assert_not_called()

    def test_existing_output_is_not_overwritten(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "output.dll"
            output.write_bytes(b"keep")
            with self.assertRaises(ValueError):
                fetch.publish(output, b"replace", fetch.DLL)
            self.assertEqual(output.read_bytes(), b"keep")

    def test_member_name_count_length_and_hash(self):
        # Use a tiny synthetic lock to exercise member-level checks separately
        # from the package hash checked by fetch().
        with patch.object(fetch, "DLL", (3, "0" * 64)):
            for members in [[("other.dll", b"abc")],
                            [(fetch.MEMBER, b"abc")] * 2,
                            [(fetch.MEMBER, b"abcd")],
                            [(fetch.MEMBER, b"abc")]]:
                with self.subTest(members=members):
                    data = io.BytesIO()
                    with zipfile.ZipFile(data, "w") as archive, warnings.catch_warnings():
                        warnings.filterwarnings("ignore", message="Duplicate name")
                        for name, content in members:
                            archive.writestr(name, content)
                    with self.assertRaises(ValueError):
                        fetch.read_member(data.getvalue())


if __name__ == "__main__":
    unittest.main()
