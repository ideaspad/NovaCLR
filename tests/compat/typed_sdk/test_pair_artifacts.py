"""Shape and corruption controls for the paired SDK evidence reader.

These small, synthetic encoding examples do not execute or certify an SDK.
"""
import copy
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

import check_pair_artifacts as audit


def leb(n):
    return bytes([n]) if n < 128 else bytes([128 | (n & 127)]) + leb(n >> 7)


def section(kind, content):
    return bytes([kind]) + leb(len(content)) + content


def segment(address, block):
    return b"\0\x41" + leb(address) + b"\x0b" + leb(len(block)) + block


def module(*segments):
    return b"\0asm\1\0\0\0" + section(11, leb(len(segments)) + b"".join(segments))


class EmbeddedTableTests(unittest.TestCase):
    def setUp(self):
        self.files = {"b.txt": b"ok\n", "a.dll": b"ABC"}
        # At address 1024, '/a.dll\0' followed by ABC, then '/b.txt\0'
        # followed by ok and LF. The word-aligned index begins at 1044.
        self.body = b"/a.dll\0ABC/b.txt\0ok\n"
        self.table = struct.pack("<7I", 1024, 3, 1031, 1034, 3, 1041, 0)
        self.block = self.body + self.table
        self.module = module(segment(1024, self.block))

    def test_linear_offsets_with_unrelated_sections(self):
        data = self.module + section(0, b"\x01x")
        self.assertEqual(audit.check_embedded(data, self.files), 1044)

    def test_reject_wrong_payload_or_filename(self):
        for wrong in ({"a.dll": b"ABX", "b.txt": b"ok\n"}, {"c.dll": b"ABC", "b.txt": b"ok\n"}):
            with self.subTest(wrong), self.assertRaisesRegex(ValueError, "input table"):
                audit.check_embedded(self.module, wrong)

    def test_reject_each_changed_field_and_terminator(self):
        for i in range(7):
            table = bytearray(self.table)
            table[i * 4] ^= 1
            data = module(segment(1024, self.body + table))
            with self.subTest(i), self.assertRaisesRegex(ValueError, "pointer mismatch"):
                audit.check_embedded(data, self.files)

    def test_reject_bytes_in_custom_or_passive_segment(self):
        ordinary = segment(2048, b"other")
        custom = module(ordinary) + section(0, b"\x01x" + self.block)
        passive = module(ordinary, b"\x01" + leb(len(self.block)) + self.block)
        for wrong in (custom, passive):
            with self.assertRaisesRegex(ValueError, "input table"):
                audit.check_embedded(wrong, self.files)

    def test_reject_truncation_overflow_overlap_and_bad_address(self):
        one = segment(1024, self.block)
        errors = [self.module[:-1], self.module + b"\x0b" + b"\x80" * 5,
                  module(one, segment(1025, b"x")), module(b"\0\x41\x7f\x0b\x01x"),
                  module(one) + section(11, b"\0"), module(b"\x02\x01" + one[1:])]
        for data in errors:
            with self.subTest(data=data[:10]), self.assertRaises(ValueError):
                audit.check_embedded(data, self.files)

    def test_reject_wrong_platform_loader_and_peer_output(self):
        with TemporaryDirectory() as work:
            folder = Path(work)
            for filename, payload in self.files.items():
                (folder / filename).write_bytes(payload)
            header = b"MZ" + bytes(58) + struct.pack("<I", 64) + b"PE\0\0\x64\x86"
            loader = b"wasmBinaryFile='client.wasm'; __emscripten_fs_load_embedded_files"
            client = {"client.exe": header, "client.js": loader, "client.wasm": self.module,
                      "windows.txt": b"one\r\ntwo\r\n", "wasm.txt": b"one\ntwo\n"}
            for name, data in client.items():
                (folder / name).write_bytes(data)
            audit.check_client(folder, self.files)
            changes = [("client.exe", header[:-2] + b"\x4c\x01", "Windows x64"),
                       ("client.js", loader.replace(b"client.wasm", b"wrong.wasm"), "Node"),
                       ("client.js", loader.split(b";")[0], "Node"),
                       ("wasm.txt", b"two\none\n", "outputs differ")]
            for name, wrong, reason in changes:
                with self.subTest(name), self.assertRaisesRegex(ValueError, reason):
                    (folder / name).write_bytes(wrong)
                    audit.check_client(folder, self.files)
                (folder / name).write_bytes(client[name])


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        suites = {}
        for name, files in audit.SUITES.items():
            target = self.folder / name
            target.mkdir()
            client = "consumer.cpp" if name == "virtual_delegates" else "consumer.c"
            row = {k: "a" * 64 for k in audit.ROW}
            row.update(lines=1, inputs={}, client=audit.digest(audit.check_pair.COMPAT / name / client))
            for file in files:
                path = target / file
                path.write_bytes(f"{name}/{file}".encode())
                row["inputs"][file] = audit.digest(path)
            suites[name] = row
        self.report = {k: "a" * 64 for k in audit.TOP}
        self.report.update(subject="NovaCLR C ABI static interpreter", suites=suites, node="v26.13.0",
                           emcc="emcc (Emscripten gcc/clang-like replacement + linker emulating GNU ld) "
                                "3.1.56 (57b21b8fdcbe3ebb523178b79465254668eab408)")
        self.summary = self.folder / "summary.json"
        self.summary.write_text(json.dumps(self.report), encoding="utf-8")
        self.pin = audit.digest(self.summary)

    def with_cache(self):
        record = copy.deepcopy(self.report)
        record["reused_inputs"] = {"suites": sorted(set(audit.SUITES) - audit.UNSHARED),
                                   "summary_sha256": self.pin}
        return record

    def test_prior_inputs_only(self):
        audit.check_metadata(self.report)
        self.assertEqual(audit.check_cache(self.report, None, None), 0)
        reused = self.with_cache()
        for name in audit.UNSHARED:
            for file in audit.SUITES[name]:
                (self.folder / name / file).unlink()
        self.assertEqual(audit.check_cache(reused, self.folder, self.pin), 21)

    def test_reject_unproved_cache_or_changed_current_copy(self):
        record = self.with_cache()
        with self.assertRaises(ValueError):
            audit.check_cache(record, None, None)
        with self.assertRaises(ValueError):
            audit.check_cache(record, self.folder, "a" * 64)
        with self.assertRaises(ValueError):
            audit.check_cache(self.report, self.folder, self.pin)
        record["suites"]["generic_static_exec"]["inputs"]["readonly.dll"] = "b" * 64
        with self.assertRaisesRegex(ValueError, "changed cached input"):
            audit.check_cache(record, self.folder, self.pin)

    def test_reject_cache_relabel_or_modified_prior(self):
        record = self.with_cache()
        record["reused_inputs"]["suites"].append("linq_exec")
        with self.assertRaisesRegex(ValueError, "fixture declaration"):
            audit.check_cache(record, self.folder, self.pin)
        (self.folder / "generic_static_exec/readonly.dll").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "prior inputs"):
            audit.check_cache(self.with_cache(), self.folder, self.pin)

    def test_reject_bad_fields_or_counts(self):
        for key in ("subject", "node", "emcc"):
            with self.subTest(key), self.assertRaises(ValueError):
                audit.check_metadata({**self.report, key: "unknown"})
        for value in (True, False, 1.0, 0, -1):
            self.report["suites"]["array_ops"]["lines"] = value
            with self.subTest(value), self.assertRaisesRegex(ValueError, "positive line count"):
                audit.check_metadata(self.report)

    def test_reject_old_static_inventory_and_duplicate_images(self):
        inputs = self.report["suites"]["generic_static_exec"]["inputs"]
        inputs["readonly.dll"] = inputs["mismatch.dll"]
        with self.assertRaisesRegex(ValueError, "negative images"):
            audit.check_metadata(self.report)
        del inputs["readonly.dll"], inputs["mismatch.dll"]
        with self.assertRaisesRegex(ValueError, "input inventory"):
            audit.check_metadata(self.report)

    def test_duplicate_json_keys_rejected_after_repin(self):
        self.summary.write_bytes(b'{"suites":{"row":1,"row":2}}')
        with self.assertRaisesRegex(ValueError, "duplicate JSON"):
            audit.read_record(self.folder, audit.digest(self.summary))

    def test_reject_sdk_package_as_windows_install(self):
        (self.folder / "manifest.json").write_bytes(b"{}")
        with self.assertRaisesRegex(ValueError, "ordinary Windows"):
            audit.check(self.folder, self.folder, self.pin)

    def test_only_normalize_crlf(self):
        self.assertEqual(audit.output_records(b"a\r\nb\r\n"), audit.output_records(b"a\nb\n"))
        for sep in ("\r", "\x0b", "\f", "\u2028", "\u2029"):
            with self.subTest(sep), self.assertRaisesRegex(ValueError, "separator"):
                audit.output_records(f"a{sep}b".encode())


if __name__ == "__main__":
    unittest.main()
