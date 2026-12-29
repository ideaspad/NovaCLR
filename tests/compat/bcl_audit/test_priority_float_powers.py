"""Positive and negative replay cases for the two floating point power predicates."""
from collections import Counter
import unittest

from priority_float_powers import NESTED, migration, popcount, sample


def fixture():
    old, new, managed = [], [], []
    for site in sorted(migration.sites, key=lambda item: item.key in migration.controls):
        before, after = migration.routes(site)
        for visit in range(migration.expected[site]):
            root = site.dispatch("28", site.raw)
            old.extend((root, before))
            new.extend((root, after))
            managed.extend(migration.events(site, visit))
    return old, new, managed


def declarations():
    return [row.copy() for row in migration.declarations.values()] + [popcount("06002CFD")]


class PowerReplay(unittest.TestCase):
    def test_inventory(self):
        old, new, managed = fixture()
        self.assertEqual((len(old), len(new), len(managed)), (230, 230, 746))
        counts = migration.compare(old, new, [], managed)
        self.assertEqual(counts, migration.expected)
        self.assertEqual(counts.total(), 115)
        table = declarations()
        changes, tasks = migration.classify(table, counts)
        self.assertEqual(tasks["TOTAL"], Counter({"ORIGINAL": 3, "NATIVE+ORIGINAL": 3}))
        self.assertEqual(len(changes), 6)
        self.assertEqual(sum(int(row["events"]) for row in changes), 746)
        for row in changes:
            if row["name"] != "IsPow2":
                continue
            self.assertEqual((row["direct"], row["exponent_reads"], row["significand_reads"],
                              row["popcnt_checks"], row["software_calls"], row["events"]),
                             ("50", "22", "22", "5", "5", "373"))
        for kind in ("Single", "Double"):
            self.assertEqual(sample(kind, 3), 1)
            self.assertEqual(sample(kind, 4), 1 << (31 if kind == "Single" else 63))
            self.assertEqual(sample(kind, 9), 0)
            with self.assertRaises(ValueError):
                sample(kind, 50)

    def test_wrong_route_or_visit(self):
        old, new, events = fixture()
        for left, right in ((old, old), (old[2:], new[2:]), (old + old[:2], new + new[:2]),
                            (old, [new[100], *new[1:]]), ([old[0], old[101], *old[2:]], new)):
            with self.assertRaises(ValueError):
                migration.compare(left, right, [], events)

    def test_wrong_hardware_or_software_path(self):
        old, new, events = fixture()
        for needle, replacement in ((b"::get_IsSupported", b"::PopCount"),
                                    (b"::get_IsSupported\tservice", b"::get_IsSupported\tenter"),
                                    (b"g__SoftwareFallback|23_0", b"g__SoftwareFallback|22_0"),
                                    (b"06007841", b"06007843"), (b"2B00023B", b"2B000239"),
                                    (b"IL_0015", b"IL_0016")):
            index = next(i for i, event in enumerate(events) if needle in event)
            changed = events.copy()
            changed[index] = events[index].replace(needle, replacement)
            with self.assertRaises(ValueError):
                migration.compare(old, new, [], changed)
        for wrong in (events[:-1], events + events[:1], events[1:]):
            with self.assertRaises(ValueError):
                migration.compare(old, new, [], wrong)

    def test_adjacent_managed_history(self):
        # BitOperations.PopCount may enter through an unrelated root. A prior
        # event must remain in its original position, not just in the multiset.
        old, new, events = fixture()
        site = next(s for s in migration.sites if s.key not in migration.controls)
        _, route = migration.routes(site)
        historical = list(migration.events(site, 3))
        first = len(list(migration.events(site, 0)))
        left = [*old[:2], route, *old[2:]]
        right = [*new[:2], route, *new[2:]]
        merged = [*events[:first], *historical, *events[first:]]
        self.assertEqual(migration.compare(left, right, historical, merged), migration.expected)
        for damaged in (events, [*historical, *events], [*events, *historical],
                        [*merged[:first], *historical, *merged[first:]]):
            with self.assertRaises(ValueError):
                migration.compare(left, right, historical, damaged)

    def test_first_nested_observation_and_native_controls(self):
        table = declarations()
        changes, tasks = migration.classify(table, migration.expected)
        self.assertEqual(tasks["TOTAL"], Counter({"ORIGINAL": 3, "NATIVE+ORIGINAL": 3}))
        by_token = {row["tokens"]: row for row in changes}
        for token, (_, _, _, handler, caller, offset) in NESTED.items():
            row = by_token[token]
            self.assertEqual(row["nested_site"], f"{caller}/{offset}")
            self.assertEqual((row["direct"], row["nested"]), ("0", "5"))
            self.assertEqual(row["native_controls"], "5" if handler else "0")
            self.assertEqual(row["after"], "NATIVE+ORIGINAL" if handler else "ORIGINAL")
            self.assertEqual(row["handler_ids"], "MathScalar/" + handler if handler else "")
            self.assertEqual(next(r for r in table if r["tokens"] == token)["after"], row["after"])
        old, new, events = fixture()
        # The last five visits belong to a retained native PopCount control.
        with self.assertRaises(ValueError):
            migration.compare(old[:-2], new[:-2], [], events)
        with self.assertRaises(ValueError):
            migration.compare(old, [*new[:-1], new[1]], [], events)

    def test_wrong_nested_ledger(self):
        for token in NESTED:
            for field, value in (("signature", "cc=00 arity=0 required=1 (UInt16)->Int32"),
                                 ("after", "ORIGINAL"), ("handler_ids", "MathScalar/00003008"),
                                 ("type", "System.Int32"), ("assembly_identity", "Incorrect")):
                table = declarations()
                next(row for row in table if row["tokens"] == token)[field] = value
                with self.assertRaises(ValueError):
                    migration.classify(table, migration.expected)
        for table in (declarations()[:-1], declarations() + [popcount("06002CFD")]):
            with self.assertRaises(ValueError):
                migration.classify(table, migration.expected)

    def test_wrong_ledger(self):
        for key, value in (("name", "IsInteger"), ("handler_ids", "MathScalar/00002F08"),
                           ("signature", "cc=00 arity=0 required=1 (UInt32)->Boolean")):
            table = declarations()
            table[0][key] = value
            with self.assertRaises(ValueError):
                migration.classify(table, migration.expected)


if __name__ == "__main__":
    unittest.main()
