"""Negative controls for the supplemental literal index. No direct load credits."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import literal_semantics as sem


class SemanticControls(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.info = cls.replay / "literal_info"
        cls.inline = cls.replay / "literals"
        cls.records = sem.preflight.read_rows(Path(__file__).with_name("literal-fields.csv"))
        cls.hosts = {label: sem.digest(cls.replay / file) for label, file in sem.HOSTS.items()}
        cls.ir, cls.code = sem.decode(cls.info / "LiteralInfo.dll", cls.inline / "Inline.dll")
        cls.fields = {sem.raw.key(field): field for field in cls.records}

    def copy(self, folder, files):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        dest = Path(temp.name)
        for file in (*files, "summary.json"):
            shutil.copyfile(folder / file, dest / file)
        return dest

    def test_identity_and_coverage(self):
        tokens = sem.info_evidence(self.info, self.hosts, self.records, self.ir)
        inlined = sem.inline_evidence(self.inline, self.surface, self.hosts, self.fields, self.code)
        self.assertEqual(len(tokens), 46)
        self.assertEqual(set(tokens), set(inlined))
        self.assertEqual(len({x for methods in tokens.values() for x in methods}), 276)
        self.assertEqual(len(set(inlined.values())), 46)
        managed = sem.preflight.read_rows(Path(__file__).with_name("evidence.csv"))
        self.assertTrue(set(tokens).isdisjoint(sem.raw.key(r) for r in managed if r["level"] == "MANAGED_CASE"))

    def test_wrong_batch(self):
        wrong = dict(self.hosts, native=self.hosts["plain"])
        with self.assertRaisesRegex(ValueError, "FieldInfo batch"):
            sem.info_evidence(self.info, wrong, self.records, self.ir)
        with self.assertRaisesRegex(ValueError, "inline input"):
            sem.inline_evidence(self.inline, self.surface, wrong, self.fields, self.code)
        folder = self.copy(self.info, sem.INFO_FILES)
        report = folder / "summary.json"
        old = json.loads(report.read_bytes())
        old["expect_unsupported"] = True
        report.write_text(json.dumps(old))
        with self.assertRaisesRegex(ValueError, "FieldInfo batch"):
            sem.info_evidence(folder, self.hosts, self.records, self.ir)

    def test_wrong_pe_or_declaration(self):
        with self.assertRaisesRegex(ValueError, "fixture DLL"):
            sem.decode(self.inline / "Inline.dll", self.info / "LiteralInfo.dll")
        for column in ("name", "value", "signature", "assembly_identity"):
            records = deepcopy(self.records)
            records[0][column] += "1"
            with self.subTest(column=column), self.assertRaises(ValueError):
                sem.info_evidence(self.info, self.hosts, records, self.ir)
        swapped = list(self.ir)
        swapped[0] = swapped[0].replace("\tMD5", "\tSHA1")
        with self.assertRaisesRegex(ValueError, "PE target"):
            sem.info_evidence(self.info, self.hosts, self.records, swapped)

    def test_rejects_incorrect_projection(self):
        folder = self.copy(self.info, sem.INFO_FILES)
        source = folder / "oracle.out"
        rows = sem.lines(source)
        for index in range(6):
            row = rows[index].split("\t")
            row[3] = str(int(row[3]) ^ 1)
            changed = [*rows[:index], "\t".join(row), *rows[index + 1:]]
            source.write_text("\n".join(changed) + "\n", encoding="ascii", newline="\n")
            with self.subTest(member=sem.NAMES[index]), self.assertRaisesRegex(ValueError, "FieldInfo value"):
                sem.info_evidence(folder, self.hosts, self.records, self.ir)

    def test_rejects_missing_or_reordered_traces(self):
        folder = self.copy(self.info, sem.INFO_FILES)
        for name in ("raw.tsv", "reject-raw.tsv", "reject-native.err", "reject-plain.err", "plain.out"):
            path = folder / name
            original = path.read_bytes()
            rows = original.splitlines(keepends=True)
            for modified in (rows[1:], [rows[1], rows[0], *rows[2:]]):
                path.write_bytes(b"".join(modified))
                with self.subTest(name=name), self.assertRaises(ValueError):
                    sem.info_evidence(folder, self.hosts, self.records, self.ir)
                path.write_bytes(original)

    def test_rejects_forged_inline_result_and_il(self):
        folder = self.copy(self.inline, sem.INLINE_FILES)
        lines = sem.lines(folder / "cases.tsv")
        # F00000 is in the overlap. Recompute the digest to exercise semantic checks.
        lines[0] = lines[0].replace("\t0\t", "\t1\t", 1)
        path = folder / "cases.tsv"
        path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
        report = folder / "summary.json"
        data = json.loads(report.read_bytes())
        data["files"][path.name] = sem.digest(path)
        report.write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError, "inline value"):
            sem.inline_evidence(folder, self.surface, self.hosts, self.fields, self.code)
        forged = [self.code[0] + "00", *self.code[1:]]
        with self.assertRaisesRegex(ValueError, "inline projection"):
            sem.inline_evidence(self.inline, self.surface, self.hosts, self.fields, forged)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--replay", type=Path, required=True)
    parser.add_argument("--surface", type=Path, required=True)
    args = parser.parse_args()
    SemanticControls.replay = args.replay.resolve(strict=True)
    SemanticControls.surface = args.surface.resolve(strict=True)
    unittest.main(argv=[sys.argv[0]])
