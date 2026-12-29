"""Regression checks for the extra literal evidence, independent of direct index totals."""
import argparse
from copy import deepcopy
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import literal_evidence as literals


class LiteralControls(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.decoded = literals.inspect(cls.replay / "run")

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        for name in literals.MODULES:
            (self.folder / name).mkdir()
            for file in literals.FILES:
                shutil.copyfile(self.replay / "run" / name / file, self.folder / name / file)

    def test_complete(self):
        literals.check_runs(self.folder, self.decoded)
        self.assertEqual(len({f["token"] + f["identity"] for f in self.decoded}), 46)
        self.assertEqual(len({f["member"] for f in self.decoded}), 46)

    def test_remainder_partition(self):
        header = ["task", "specialty", "scope", "evidence", *literals.evidence.KEY]
        fields = literals.read_lines(literals.PROBE / "fields.tsv")
        direct = []
        for line in fields:
            task, identity, owner, name, signature = line.split("\t")
            record = [task, "", "public", "NO_CASE_INDEX", identity, owner, "field", name, signature]
            direct.append(dict(zip(header, record, strict=True)))
        verified = {literals.key(r): r["task"] for r in direct}
        path = self.folder / "remaining.csv"
        literals.write_csv(path, header, [])
        self.assertEqual(literals.check_remainder(path, direct, verified), 0)
        self.assertEqual(path.read_bytes(), (",".join(header) + "\n").encode("ascii"))
        for change in (direct[:-1], direct + [direct[0]],
                       [dict(direct[0], scope="protected"), *direct[1:]],
                       [dict(direct[0], task="TASK-030"), *direct[1:]]):
            with self.assertRaises(ValueError):
                literals.check_remainder(path, change, verified)
        extra = dict(direct[0], kind="method")
        historical = [*direct, extra]
        with self.assertRaisesRegex(ValueError, "incorrect literal remainder"):
            literals.check_remainder(path, historical, verified)
        path = self.folder / "historical.csv"
        literals.write_csv(path, header, [list(extra.values())])
        self.assertEqual(literals.check_remainder(path, historical, verified), 1)
        with self.assertRaisesRegex(ValueError, "incorrect literal remainder"):
            literals.check_remainder(path, direct, verified)
        for bad in (b"", b"task,type\n", b"\n"):
            path.write_bytes(bad)
            with self.assertRaisesRegex(ValueError, "invalid remainder header"):
                literals.check_remainder(path, direct, verified)

    def test_rejects_forged_values(self):
        for column in ("member", "value"):
            rows = deepcopy(self.decoded)
            rows[0][column] = rows[1][column]
            with self.subTest(column=column), self.assertRaises(ValueError):
                literals.check_runs(self.folder, rows)

    def test_rejects_missing_evidence(self):
        for name in literals.MODULES:
            for file in ("raw.tsv", "cases.tsv", "sites.tsv"):
                path = self.folder / name / file
                data = path.read_bytes()
                path.write_bytes(data[data.index(b"\n") + 1:])
                with self.subTest(part=name, file=file), self.assertRaises(ValueError):
                    literals.check_runs(self.folder, self.decoded)
                path.write_bytes(data)

    def test_rejects_reordered_controls(self):
        for part in literals.MODULES:
            path = self.folder / part / "raw.tsv"
            data = path.read_bytes()
            rows = data.splitlines(keepends=True)
            i = next(i for i, row in enumerate(rows) if b"::R00" in row or b"::F00" in row)
            rows[i], rows[i+1] = rows[i+1], rows[i]
            path.write_bytes(b"".join(rows))
            with self.subTest(part=part), self.assertRaisesRegex(ValueError, "sequence"):
                literals.check_runs(self.folder, self.decoded)
            path.write_bytes(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--replay", type=Path, required=True)
    LiteralControls.replay = parser.parse_args().replay.resolve(strict=True)
    unittest.main(argv=[sys.argv[0]])
