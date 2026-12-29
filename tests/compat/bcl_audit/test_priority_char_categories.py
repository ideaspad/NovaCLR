"""Synthetic checks for batch 31. Real execution requires replaying both captures."""
from collections import Counter
from functools import lru_cache
import unittest

from priority_char_categories import INFO, MIGRATION, MIXED, REFERENCE, UNITS, check_history
from priority_replay import CORE_SHA, Site, physical, signed


# Independent inventory of caller MemberRefs and both overloads in the pinned PE.
SITES = (
    ("IsDigit", "06000E34", "0022", "095A", "0C", "06000E59", "001C", "0969"),
    ("IsLower", "06000E3C", "0065", "095F", "11", "06000E5C", "0064", "096E"),
    ("IsUpper", "06000E3B", "00C8", "0965", "18", "06000E6A", "00CD", "0974"),
)


@lru_cache
def sample():
    left, right, current = [], [], []
    for name, token, offset, operand, op, alias, other_il, other_ref in SITES:
        for site in (Site(token, "CharCases::Units", "0600034D", "IL_" + offset, "0A00" + operand),
                     Site(alias, "CharCases::Scalars", "0600034E", "IL_" + other_il, "0A00" + other_ref)):
            call = site.dispatch("28", site.raw)
            old = site.dispatch("1005E", "000000" + op)
            new = old if site.key == alias else site.dispatch("20000", token, "System.Char::" + name)
            for visit in range(50):
                left.extend((call, old))
                right.extend((call, new))
                current.extend(MIGRATION.events(site, visit))
    return tuple(left), tuple(right), (), tuple(current)


def streams():
    return [list(rows) for rows in sample()]


def index():
    return [row.copy() for row in (*MIGRATION.declarations.values(), *MIXED.values())]


def history():
    info, reference = MIGRATION.retained[INFO], MIGRATION.retained[REFERENCE]
    calls = [info.dispatch("28", "0A0047ED"), info.dispatch("1005E", "0000001A")] * 50
    calls.extend([reference.dispatch("28", "2B000361"), reference.dispatch("10087", "00140000")] * 5)
    events = []
    for _ in range(24):
        for caller, offset in (("06003390", "0005"), ("06003390", "001B"),
                               ("06003390", "0045"), ("0600337F", "000C")):
            for action in ("enter", "return"):
                events.append(physical(("CharCases::Units", CORE_SHA, caller, "IL_" + offset, "2B00015A",
                                        CORE_SHA, REFERENCE, "System.Runtime.InteropServices.MemoryMarshal::GetReference",
                                        action)))
    return calls, events


class TestCategories(unittest.TestCase):
    def test_physical_sites_and_event_counts(self):
        self.assertEqual(UNITS[6:9], (0x2028, 0x2029, 0x3000))
        self.assertEqual(UNITS[34:38], (0xD800, 65, 0xDFFF, 0xD801))
        visits = MIGRATION.compare(*sample())
        self.assertEqual((len(visits), visits.total()), (6, 300))
        self.assertEqual(Counter(x.rstrip().rsplit(b"\t", 1)[1] for x in sample()[3]),
                         {b"enter": 1522, b"return": 1522, b"service": 412})
        edges = MIGRATION.edges(visits)
        self.assertEqual((len(edges), edges.total()), (23, 1372))
        self.assertEqual(edges["06000E34", "IL_000D", "06000E35"], 26)
        self.assertEqual(edges["06003389", "IL_0001", "0600338E"], 72)
        self.assertEqual(edges["0600338E", "IL_0001", "06003390"], 72)

    def test_retained_string_signature_and_alias(self):
        table = index()
        table.append(dict(table[0], module="Other"))
        changes, tasks = MIGRATION.classify(table, MIGRATION.expected)
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 4, "ORIGINAL": 3, "NATIVE+ORIGINAL": 2})
        delta = [r for r in changes if r["after"] == "ORIGINAL"]
        self.assertEqual([r["events"] for r in delta], ["1100", "1178", "1178"])
        self.assertEqual([r["helper_entries"] for r in delta], ["440", "466", "466"])
        self.assertEqual([r["services"] for r in delta], ["120", "146", "146"])
        original = {row["tokens"]: row for row in table[:-1]}
        for change in delta:
            alias = original[change["retained_token"]]
            self.assertEqual(change["name"], alias["name"])
            self.assertEqual(change["prior_handler"], alias["handler_ids"])
            self.assertEqual(alias["after"], "NATIVE")
            self.assertEqual(change["after"], "ORIGINAL")
            self.assertEqual(change["handler_ids"], "")
            self.assertEqual((change["direct"], change["retained_direct"]), ("50", "50"))
            self.assertEqual((change["latin1"], change["unicode"]), ("26", "24"))

    def test_nested_mixed_and_history_correction(self):
        changes, tasks = MIGRATION.classify(index(), MIGRATION.expected)
        self.assertEqual(len(changes), 5)
        self.assertEqual(sum(int(row["direct"]) for row in changes), 150)
        self.assertEqual(sum(int(row["events"]) for row in changes), 3456)
        mixed = {row["tokens"]: row for row in changes if row["after"] == "NATIVE+ORIGINAL"}
        self.assertEqual(set(mixed), {INFO, REFERENCE})
        for key, native, prior, added in ((INFO, "50", "0", "72"), (REFERENCE, "5", "96", "288")):
            row = mixed[key]
            self.assertEqual(row["handler_ids"], MIXED[key]["handler_ids"])
            self.assertEqual((row["direct"], row["retained_direct"]), ("0", native))
            self.assertEqual((row["prior_nested"], row["new_nested"]), (prior, added))
            self.assertEqual(tasks[row["task"]]["NATIVE+ORIGINAL"], 1)

    def test_previous_original_and_native_witnesses(self):
        calls, events = history()
        check_history(calls, events, MIGRATION.retained)
        for before, after in ((b"2B000361", b"2B000360"), (b"00140000", b"00140001"),
                              (b"0000001A", b"00000019"), (b"IL_0056", b"IL_0057")):
            changed = [row.replace(before, after) for row in calls]
            with self.assertRaises(ValueError):
                check_history(changed, events, MIGRATION.retained)
        for changed in (events[:-1], events + events[:1], events[::-1],
                        [row.replace(b"2B00015A", b"2B000159") for row in events]):
            with self.assertRaises(ValueError):
                check_history(calls, changed, MIGRATION.retained)

    def test_mismatched_and_repeated_visits(self):
        left, right, prior, current = streams()
        for log in [left[:-1], left + left[:1]]:
            with self.assertRaisesRegex(ValueError, "length"):
                MIGRATION.compare(log, right, prior, current)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            MIGRATION.compare(left + left[:2], right + right[:2], prior, current)
        with self.assertRaisesRegex(ValueError, "missing"):
            MIGRATION.compare(left[:-2], right[:-2], prior, current)

    def test_alias_cannot_be_migrated(self):
        for start in (0, 200, 400):
            args = streams()
            right = args[1]
            right[start + 101] = right[start + 1]
            with self.assertRaisesRegex(ValueError, "current route"):
                MIGRATION.compare(*args)

    def test_unrelated_and_wrong_routes(self):
        for stream, number, before, after in (
                (0, 1, b"0000000C", b"00000011"), (1, 1, b"06000E34", b"06000E3C"),
                (1, 1, b"06000E34", b"06000E59"), (1, 0, b"0A00095A", b"0A000969")):
            args = streams()
            modified = args[stream][number].replace(before, after)
            self.assertNotEqual(args[stream][number], modified)
            args[stream][number] = modified
            with self.assertRaises(ValueError):
                MIGRATION.compare(*args)

    def test_branch_exchange_preserving_counts(self):
        left, right, prior, current = streams()
        # IsDigit visits six Latin-1 units (10 events each) then U+2028 (35).
        swapped = current[60:95] + current[10:60] + current[:10] + current[95:]
        self.assertEqual(Counter(swapped), Counter(current))
        with self.assertRaisesRegex(ValueError, "tree"):
            MIGRATION.compare(left, right, prior, swapped)

    def test_wrong_raw_token_owner_or_action(self):
        for before, after in ((b"2B00022E", b"2B000033"), (b"06008379", b"06008367"),
                              (b"06003390", b"0600338E"), (b"IL_0038", b"IL_0039"),
                              (b"service", b"return"), (CORE_SHA.encode(), signed.IMAGE.encode())):
            args = streams()
            events = args[3]
            pos = next(i for i, row in enumerate(events) if b"Unsafe::ReadUnaligned" in row)
            self.assertIn(before, events[pos])
            events[pos] = events[pos].replace(before, after, 1)
            with self.assertRaisesRegex(ValueError, "tree"):
                MIGRATION.compare(*args)

    def test_previous_events_and_extra_events(self):
        left, right, prior, current = streams()
        dispatch = [right[1]]
        root = [current[0], current[9]]
        self.assertEqual(MIGRATION.compare(dispatch + left, dispatch + right, root, root + current),
                         MIGRATION.expected)
        with self.assertRaisesRegex(ValueError, "previous managed"):
            MIGRATION.compare(dispatch + left, dispatch + right, root, root[::-1] + current)
        for changed in (current[:-1], current + [current[-1]]):
            with self.assertRaises(ValueError):
                MIGRATION.compare(left, right, prior, changed)

    def test_ledger_failures(self):
        for key in ("task", "type", "module", "tokens", "signature", "handler_ids", "assembly_identity", "after"):
            for pos in (0, 1, -1, -2):
                table = index()
                table[pos][key] = "different"
                with self.assertRaises(ValueError):
                    MIGRATION.classify(table, MIGRATION.expected)
        for table in [index() + index()[:1], index()[1:], index() + index()[-1:], index()[:-1]]:
            with self.assertRaises(ValueError):
                MIGRATION.classify(table, MIGRATION.expected)
        wrong = MIGRATION.expected.copy()
        wrong[next(iter(wrong))] -= 1
        with self.assertRaises(ValueError):
            MIGRATION.classify(index(), wrong)


if __name__ == "__main__":
    unittest.main()
