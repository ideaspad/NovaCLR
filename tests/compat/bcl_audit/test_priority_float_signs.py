"""Validate Sign call-site identity, exceptional outcomes and forwarded frames."""
import unittest

from priority_float_signs import fault, migration


def fixture():
    old, new, events = [], [], []
    for site in migration.sites:
        prior, normal = migration.routes(site)
        for index in range(migration.expected[site]):
            raw = site.dispatch("28", site.raw)
            old.extend((raw, prior))
            current = normal.replace(b"\t20000\t", b"\t20001\t") if fault(site, index) else normal
            new.extend((raw, current))
            events.extend(migration.events(site, index))
    return old, new, events


class SignReplay(unittest.TestCase):
    def test_returns_and_throws(self):
        old, new, events = fixture()
        counts = migration.compare(old, new, [], events)
        self.assertEqual((len(counts), counts.total(), len(events)), (6, 30, 110))
        self.assertEqual(sum(b"\t20001\t" in row for row in new), 2)
        self.assertEqual(sum(row.endswith(b"\tthrow\n") for row in events), 2)
        table = [r.copy() for r in migration.declarations.values()]
        delta, tasks = migration.classify(table, counts)
        self.assertEqual(sum(int(r["events"]) for r in delta), 110)
        self.assertEqual(tasks["TOTAL"]["ORIGINAL"], 5)
        self.assertEqual([(r["tokens"], r["throws"]) for r in delta if r["throws"] != "0"],
                         [("0600068A", "2")])

    def test_wrong_exit_status_and_same_memberref(self):
        old, new, events = fixture()
        for code, replacement in ((b"\t20001\t", b"\t20000\t"), (b"\t20000\t", b"\t20001\t")):
            pos = next(i for i, line in enumerate(new) if code in line and b"::Failures\t" in line)
            altered = new.copy()
            altered[pos] = altered[pos].replace(code, replacement)
            with self.assertRaises(ValueError):
                migration.compare(old, altered, [], events)
        # The same MemberRef in another caller cannot cover the failure probe.
        shared = [i for i, line in enumerate(new) if b"\t0A001668\t" in line]
        self.assertEqual(len(shared), 10)
        wrong = new.copy()
        wrong[shared[0]] = new[shared[-1]]
        with self.assertRaises(ValueError):
            migration.compare(old, wrong, [], events)

    def test_preserve_other_handlers_and_history(self):
        old, new, events = fixture()
        generic = b"Entry::Generic\tIL_0001\t10119\t0C00004D\tEntry::GenericSingle\t06000001\n"
        site = next(site for site in migration.sites if site.key == "MathF")
        _, managed = migration.routes(site)
        previous = list(migration.events(site, 0))
        left = [generic, managed, *old]
        right = [generic, managed, *new]
        current = [*previous, *events]
        self.assertEqual(migration.compare(left, right, previous, current), migration.expected)
        with self.assertRaises(ValueError):
            migration.compare(left, [generic.replace(b"0C00004D", b"0D00004D"), *right[1:]], previous, current)
        with self.assertRaises(ValueError):
            migration.compare(left, right, previous, [*events, *previous])

    def test_ledger_binding_and_counts(self):
        rows = [r.copy() for r in migration.declarations.values()]
        for field, value in (("type", "System.Half"), ("handler_ids", "MathScalar/00000184"),
                             ("signature", "cc=00 arity=0 required=1 (Int32)->Int32"),
                             ("tokens", "0600068C"), ("after", "UNKNOWN")):
            damaged = [r.copy() for r in rows]
            damaged[0][field] = value
            with self.assertRaises(ValueError):
                migration.classify(damaged, migration.expected)
        with self.assertRaises(ValueError):
            migration.classify(rows[:-1], migration.expected)
        with self.assertRaises(ValueError):
            migration.classify(rows + rows[:1], migration.expected)
        with self.assertRaises(ValueError):
            fault(migration.sites[0], 5)

    def test_wrong_resource_or_implementation(self):
        old, new, events = fixture()
        for needle, replacement in ((b"06002182", b"06001F84"), (b"06000CBA", b"06000CB9"),
                                    (b"060006C7", b"06000690"), (b"::GetResourceString", b"::Format"),
                                    (b"IL_0034", b"IL_0033"), (b"\tunwind", b"\treturn"),
                                    (b"\tthrow", b"\trethrow"), (b"\tservice", b"\tenter")):
            pos = next(i for i, line in enumerate(events) if needle in line)
            altered = events.copy()
            altered[pos] = altered[pos].replace(needle, replacement)
            with self.assertRaises(ValueError):
                migration.compare(old, new, [], altered)
        for wrong in (events[:-1], events[1:], events + events[:1]):
            with self.assertRaises(ValueError):
                migration.compare(old, new, [], wrong)


if __name__ == "__main__":
    unittest.main()
