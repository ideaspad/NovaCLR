"""Verify paired client arguments and the independent cached-input manifest."""

import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import check_pair
import wasm


class PairInputs(unittest.TestCase):
    files = ("StaticExec.dll", "statics.txt", "readonly.dll", "mismatch.dll")

    def test_static_consumer_order(self):
        # Only exercise the argument wiring here. The real SDK and interpreter
        # runs are separate, and their evidence never uses this stub.
        def reference_only(work, host):
            self.assertIsNone(host)

        with TemporaryDirectory() as folder, patch("importlib.import_module",
                                                  return_value=SimpleNamespace(verify=reference_only)):
            work = Path(folder)
            inputs, rows = wasm.prepare("generic_static_exec", work / "statics")
            self.assertIsNone(rows)
            self.assertEqual(tuple(p.name for p in inputs), self.files)
            self.assertEqual(inputs[0].parent, work / "statics/bin/Oracle/release")
            self.assertTrue(all(p.parent == work / "statics" for p in inputs[1:]))
            self.assertEqual(check_pair.SUITES["generic_static_exec"], self.files)
            owner, _ = wasm.prepare("generic_owner_exec", work / "owners")
            self.assertEqual([p.name for p in owner], ["OwnerExec.dll", "owners.txt"])

    def make_cache(self, work):
        # Distinct bytes make argument swaps observable even when lengths match.
        suites = {}
        for name, files in check_pair.SUITES.items():
            root = work / name
            root.mkdir()
            client = "consumer.cpp" if name == "virtual_delegates" else "consumer.c"
            hashes = {}
            for filename in files:
                payload = (name + "/" + filename).encode()
                (root / filename).write_bytes(payload)
                hashes[filename] = hashlib.sha256(payload).hexdigest()
            suites[name] = dict(client=wasm.digest(wasm.COMPAT / name / client), inputs=hashes)
        summary = work / "summary.json"
        summary.write_text(json.dumps({"suites": suites}), encoding="utf-8")
        return wasm.digest(summary)

    def test_reused_files_have_the_same_order_and_identity(self):
        with TemporaryDirectory() as folder:
            work = Path(folder)
            pin = self.make_cache(work)
            paths, hashes = wasm.reusable_inputs(work, pin)["generic_static_exec"]
            self.assertEqual(tuple(p.name for p in paths), self.files)
            self.assertEqual(set(hashes), set(self.files))
            for path in paths[2:]:
                with self.subTest(file=path.name):
                    original = path.read_bytes()
                    path.write_bytes(paths[0].read_bytes())
                    with self.assertRaisesRegex(ValueError, "generic_static_exec prior inputs"):
                        wasm.reusable_inputs(work, pin)
                    path.unlink()
                    with self.assertRaises(FileNotFoundError):
                        wasm.reusable_inputs(work, pin)
                    path.write_bytes(original)

    def test_two_file_static_manifest_is_not_reusable(self):
        with TemporaryDirectory() as folder:
            work = Path(folder)
            self.make_cache(work)
            summary = work / "summary.json"
            report = json.loads(summary.read_text(encoding="utf-8"))
            for filename in self.files[2:]:
                del report["suites"]["generic_static_exec"]["inputs"][filename]
            summary.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "generic_static_exec prior inputs"):
                wasm.reusable_inputs(work, wasm.digest(summary))


if __name__ == "__main__":
    unittest.main()
