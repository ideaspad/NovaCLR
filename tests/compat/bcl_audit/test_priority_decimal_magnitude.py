"""Adversarial offline checks for the two fixed Priority Decimal magnitude sites."""
from collections import Counter
from pathlib import Path
import tempfile
import unittest

from priority_decimal_magnitude import CORE_SHA, INPUTS, OUTPUTS, dependencies, migration, signed
from priority_replay import ledger, physical


def fixture():
    old, new, prior, current = [], [], [], []
    site = migration.sites[0]
    # An unchanged CopySign root before each pair of new magnitude trees.
    keep = physical(("System.Decimal::CopySign", "IL_001E", "20000", "06000417", site.entry, site.caller))
    frame = (site.entry, signed.IMAGE, site.caller, "IL_001E", "0A0015E0",
             CORE_SHA, "06000417", "System.Decimal::CopySign")
    for visit in range(len(INPUTS)):
        old.append(keep)
        new.append(keep)
        for kind in ("enter", "return"):
            prior.append(physical((*frame, kind)))
            current.append(prior[-1])
        for site in migration.sites:
            native, linked = migration.routes(site)
            root = site.dispatch("28", site.raw)
            old.extend((root, native))
            new.extend((root, linked))
            current.extend(migration.events(site, visit))
    return old, new, prior, current


class DecimalMagnitudeReplay(unittest.TestCase):
    def test_fixed_sites_paths_and_service_counts(self):
        streams = fixture()
        counts = migration.compare(*streams)
        self.assertEqual(counts.total(), 10)
        self.assertEqual(len(streams[3]) - len(streams[2]), 580)
        fields = ("direct", "abs_calls", "equality_calls", "sign_checks",
                  "comparisons", "aligned_comparisons", "services", "events")
        details = {row["name"]: tuple(int(row[key]) for key in fields)
                   for row in migration.changes(counts)}
        self.assertEqual(details, {"MaxMagnitude": (5, 10, 2, 0, 7, 5, 15, 259),
                                   "MinMagnitude": (5, 10, 3, 0, 8, 7, 21, 321)})

    def test_unsigned_low_word_and_tie_branch(self):
        # The fixed five inputs have no tie. This is a branch model check only.
        def roots(name, word):
            return [e.target for e in dependencies(name, word)][2:]

        self.assertEqual(roots("MaxMagnitude", -1), ["060003F3"])
        self.assertEqual(roots("MinMagnitude", -1), ["060003F1", "060003EF"])
        for name in ("MaxMagnitude", "MinMagnitude"):
            self.assertEqual(roots(name, 420000)[1:], ["060003EF", "0600042C"])
            self.assertNotIn("0600042C", roots(name, 419999))
            self.assertNotIn("0600042C", roots(name, 420001))

    def test_missing_duplicate_changed_and_unchanged_routes(self):
        old, new, prior, current = fixture()
        for left, right in ((old, old), (old, new[:-1]), (old[:-2], new[:-2]),
                            (old + old[1:3], new + new[1:3]), (old[:-1], new[:-1])):
            self.assertRaises(ValueError, migration.compare, left, right, prior, current)
        for stream, row, column in ((old, 2, 3), (new, 0, 1), (new, 2, 0), (new, 2, 3),
                                    (new, 4, 4), (new, 4, 5), (new, 3, 3)):
            saved = stream[row]
            fields = saved.split(b"\t")
            fields[column] = b"wrong"
            stream[row] = b"\t".join(fields)
            self.assertRaises(ValueError, migration.compare, old, new, prior, current)
            stream[row] = saved

    def test_every_event_field_and_preserved_history(self):
        old, new, prior, current = fixture()
        for target in (b"06000417", b"06000435", b"06000437", b"06000420", b"06000398",
                       b"060003EF", b"06000473", b"06000474", b"0600812F", b"06008364",
                       b"060077FE", b"06000699"):
            index = next(i for i, row in enumerate(current) if row.split(b"\t")[6] == target)
            for column in range(9):
                fields = current[index].split(b"\t")
                fields[column] = b"unwind\n" if column == 8 else b"wrong"
                bad = current.copy()
                bad[index] = b"\t".join(fields)
                self.assertRaises(ValueError, migration.compare, old, new, prior, bad)
        for bad in (current[:-1], current + current[:1], current[1:],
                    [current[0].replace(b"\n", b"\r\n"), *current[1:]]):
            self.assertRaises(ValueError, migration.compare, old, new, prior, bad)

    def test_swapping_complete_trees_preserves_counts_but_fails(self):
        old, new, prior, current = fixture()
        starts = [i for i, row in enumerate(current) if row.endswith(b"System.Decimal::CopySign\tenter\n")]
        a, b, c = starts[:3]
        swapped = current[b:c] + current[a:b] + current[c:]
        self.assertEqual(Counter(current), Counter(swapped))
        self.assertRaises(ValueError, migration.compare, old, new, prior, swapped)

    def test_exact_declarations_and_other_modules(self):
        def table():
            return [row.copy() for row in migration.declarations.values()]

        other = dict(table()[0], module="Other")
        _, tasks = migration.classify(table() + [other], migration.expected)
        self.assertEqual(tasks["TOTAL"], Counter(ORIGINAL=2, NATIVE=1))
        self.assertEqual(other["after"], "NATIVE")
        for i in (0, 1):
            for field in ("handler_ids", "assembly_identity", "type", "name", "module",
                          "signature", "tokens", "kind", "static", "after"):
                wrong = table()
                wrong[i][field] = "changed"
                self.assertRaises(ValueError, migration.classify, wrong, migration.expected)
            self.assertRaises(ValueError, migration.classify, [table()[i]], migration.expected)
            self.assertRaises(ValueError, migration.classify, [*table(), table()[i]], migration.expected)

    def test_forged_manifest_and_table(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            delta = migration.changes(migration.expected)
            ledger.write(folder / "changes.csv", list(delta[0]), delta)
            manifest = folder / "outputs.sha256"
            manifest.write_bytes(b"changed\n")
            self.assertRaisesRegex(ValueError, "manifest", migration.verify, folder, OUTPUTS)
            manifest.write_bytes("".join(f"{h}  {k}\n" for k, h in OUTPUTS.items()).encode())
            (folder / "by-task.csv").write_bytes(b"changed\n")
            self.assertRaisesRegex(ValueError, "by-task", migration.verify, folder, OUTPUTS)


if __name__ == "__main__":
    unittest.main()
