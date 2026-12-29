"""Offline controls using small synthetic records, with no SDK or process required."""
from copy import deepcopy
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

import berths as testee
from berths import matrix, sdk


class BerthEvidenceTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.rows = [[f"{i} 1 2", str(i), str(i)] for i in range(30)]
        self.rows[2][1:] = ["System.DivideByZeroException", "-1"]
        self.rows[4][1:] = ["System.OverflowException", "-2"]
        caller = "0x06000001 IL_0003"
        front = "[HarborDesk.dll!HarborDesk.Terminal.Quote]"
        tariff = "[BerthTariffs.dll!BerthTariffs.Tariff.Cents]"
        missing1 = f"{caller}: unsupported MemberRef call {front}"
        missing2 = f"0x06000001 IL_0010: assembly: missing identity {tariff}"
        div = (f"{caller}: System.DivideByZeroException {front} "
               "origin=0x06000002 IL_0008 [DockClock.dll!DockClock.Meter.BlocksOf]")
        overflow = f"{caller}: System.OverflowException {front} origin=0x06000001 IL_002A {tariff}"
        self.stderr = ("\n".join((
            "missing-scalar\tinvoke: " + missing1, "without-tariff\tinvoke: row=0 " + missing1,
            "missing-scalar\tinvoke: " + missing2, "without-clock\tinvoke: row=0 " + missing2,
            "divide-retry\tinvoke: row=2 " + div, "overflow-retry\tinvoke: row=1 " + overflow,
            "scalar\tinvoke: " + div, "scalar\tinvoke: " + overflow)) + "\n").encode()
        direct = {2: "invoke: " + div, 4: "invoke: " + overflow}
        output = ["divide-retry\t0\t1\t3", "overflow-retry\t3\t5"]
        output += [f"quote\t{i}\t{direct.get(i, row[1])}" for i, row in enumerate(self.rows)]
        output += [f"review\t{i}\t{row[2]}" for i, row in enumerate(self.rows)]
        self.stdout = ("\n".join(output) + "\n").encode()
        self.metadata = {
            "fixture_kind": testee.KIND, "release_approval": None, "consumer_sha256": "1" * 64,
            "archive_sha256": "2" * 64, "manifest_sha256": "3" * 64, "package_base_commit": "a" * 40,
            "package_inputs_sha256": "4" * 64,
            "origins": {"install": {sdk.HEADER: "5" * 64, sdk.LIB: "6" * 64},
                        "zip": {sdk.HEADER: "5" * 64, sdk.LIB: "7" * 64}},
        }
        self.report = {**deepcopy(self.metadata), "accepted": True, "clients": {},
                       "toolchain": {"VCToolsVersion": "14.44", "WindowsSDKVersion": "10.0"}}
        for group in ("install", "zip"):
            for language in ("c11", "cpp17"):
                label = group + "-" + language
                folder = self.root / label
                folder.mkdir()
                (folder / "host.exe").write_bytes(label.encode())
                (folder / "stdout.tsv").write_bytes(self.stdout)
                (folder / "diagnostics.tsv").write_bytes(self.stderr)
                cpp = language == "cpp17"
                source = "host.cpp" if cpp else "host.c"
                flags = ["/TP", "/std:c++17", "/EHsc"] if cpp else ["/TC", "/std:c11"]
                self.report["clients"][label] = {
                    "accepted": True, "returncode": 0, "imports": ["kernel32.dll"],
                    "inputs_sha256": {**self.metadata["origins"][group], source: "1" * 64},
                    "compiler_flags": ["/nologo", *flags, "/MD", "/W4", "/WX", "/utf-8", "/Iinclude",
                                       source, "/Fehost.exe", "/link", "/machine:x64", sdk.LIB],
                    "package_inputs_sha256": "4" * 64 if group == "zip" else None,
                    "package_sha256": "3" * 64 if group == "zip" else None,
                    "package_base_commit": "a" * 40 if group == "zip" else None,
                    "host_sha256": matrix.digest(folder / "host.exe"),
                    "stdout_sha256": sdk.digest(self.stdout), "diagnostics_sha256": sdk.digest(self.stderr),
                }

    def check(self, report):
        testee.check_report(self.root, report, self.metadata, self.rows)

    def test_valid_pair_has_distinct_libraries(self):
        self.check(self.report)

    def test_rejects_both_clients_of_group_substituted(self):
        for group in ("install", "zip"):
            bad = deepcopy(self.report)
            for lang in ("c11", "cpp17"):
                bad["clients"][group + "-" + lang]["inputs_sha256"][sdk.LIB] = "9" * 64
            with self.subTest(group), self.assertRaisesRegex(ValueError, "wrong library"):
                self.check(bad)

    def test_rejects_both_package_sources_substituted(self):
        for lang in ("c11", "cpp17"):
            self.report["clients"]["zip-" + lang]["package_inputs_sha256"] = "9" * 64
        with self.assertRaisesRegex(ValueError, "package_inputs"):
            self.check(self.report)

    def test_rejects_source_category_and_pins(self):
        for key, value in (("fixture_kind", "third party"), ("archive_sha256", "9" * 64),
                           ("manifest_sha256", "9" * 64), ("release_approval", True)):
            with self.subTest(key), self.assertRaisesRegex(ValueError, "origins"):
                self.check({**self.report, key: value})

    def test_rejects_missing_client(self):
        self.report["clients"].pop("install-c11")
        with self.assertRaisesRegex(ValueError, "missing C11"):
            self.check(self.report)

    def test_rejects_invalid_compilation_evidence(self):
        for change in (lambda c: c["compiler_flags"].remove("/WX"),
                       lambda c: c.update(returncode=False),
                       lambda c: c.update(imports=[]),
                       lambda c: c.update(imports=["kernel32.dll", "unreviewed.dll"])):
            bad = deepcopy(self.report)
            change(bad["clients"]["install-cpp17"])
            with self.assertRaises(ValueError):
                self.check(bad)

    def test_rejects_host_replacement(self):
        (self.root / "zip-c11/host.exe").write_bytes(b"replacement")
        with self.assertRaisesRegex(ValueError, "host.exe"):
            self.check(self.report)

    def test_rejects_output_change_despite_updated_hash(self):
        for old, new in ((b"IL_0008", b"IL_3333"), (b"review\t2\t-1", b"review\t2\t-2"),
                         (b"quote\t0\t0", b"quote\t0\t1"), (b"divide-retry\t0", b"divide-retry\t9")):
            data = self.stdout.replace(old, new, 1)
            (self.root / "zip-c11/stdout.tsv").write_bytes(data)
            self.report["clients"]["zip-c11"]["stdout_sha256"] = sdk.digest(data)
            with self.subTest(old), self.assertRaisesRegex(ValueError, "stdout line"):
                self.check(self.report)

    def test_rejects_changed_exception_origin_and_rows(self):
        for old, new in ((b"IL_0008", b"IL_4444"), (b"row=2 ", b"row=0 "),
                         (b"DockClock.dll", b"HarborDesk.dll"), (b"origin=0x06000002", b"origin=0x06000003"),
                         (b"IL_0010", b"IL_0003"), (b"missing-scalar", b"wrong-phase")):
            data = self.stderr.replace(old, new, 1)
            with self.subTest(old), self.assertRaises(ValueError):
                testee.compare(self.stdout, data, self.rows)

    def test_rejects_incomplete_archive_even_if_pinned(self):
        path = self.root / "incomplete.zip"
        with ZipFile(path, "w") as archive:
            archive.writestr("manifest.json", b"{}")
        with self.assertRaisesRegex(ValueError, "archive inventory"):
            testee.restore_archive(path, matrix.digest(path), "0" * 64, self.root)

    def test_rejects_wrong_reference_source(self):
        path = self.root / "reference.json"
        path.write_bytes(sdk.encode({"source_sha256": {}}))
        with self.assertRaisesRegex(ValueError, "provenance"):
            testee.read_reference(self.root, matrix.digest(path))

    def test_rejects_duplicate_json_fields(self):
        path = self.root / "summary.json"
        path.write_bytes(b'{"accepted":false,"accepted":true}')
        with self.assertRaisesRegex(ValueError, "canonical"):
            testee.read_record(path, matrix.digest(path))


if __name__ == "__main__":
    unittest.main()
