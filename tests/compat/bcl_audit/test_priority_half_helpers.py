"""Check the isolated Half projection and both cumulative five-entry executions."""
from copy import deepcopy
import unittest

from predicate_combined import Combined
from priority_half_helpers import HELPERS, HalfCalls
from test_priority_wrapped_predicates import repeat


class HelperTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.check = HalfCalls()

    def test_mixed_helpers_keep_their_direct_handlers(self):
        streams = repeat(self.check)
        counts = self.check.compare(*streams)
        self.assertEqual((len(streams[-1]), counts.total()), (77, 520))
        table = deepcopy(self.check.declarations)
        changes, tasks = self.check.classify(list(table.values()), counts)
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 0, "ORIGINAL": 2, "NATIVE+ORIGINAL": 2})
        self.assertEqual(len(changes), 4)
        for key, row in table.items():
            self.assertEqual(row["before"], "NATIVE")
            change = next(d for d in changes if d["name"] == key)
            if key in HELPERS:
                self.assertEqual(row["after"], "NATIVE+ORIGINAL")
                self.assertEqual(row["handler_ids"], self.check.declarations[key]["handler_ids"])
                self.assertEqual(change["nested"], "5")
                self.assertEqual(int(change["controls"]), HELPERS[key][2])
                self.assertEqual(change["direct"], "0")
            else:
                self.assertEqual((row["after"], row["handler_ids"]), ("ORIGINAL", ""))
                self.assertEqual((change["direct"], change["controls"]), ("5", "0"))

    def test_unrecognized_helper_inventory(self):
        for key in HELPERS:
            for field in ("assembly_identity", "tokens", "task", "handler_ids", "signature", "after"):
                table = deepcopy(self.check.declarations)
                table[key][field] = "NATIVE+ORIGINAL" if field == "after" else "wrong"
                with self.subTest(key=key, field=field), self.assertRaises(ValueError):
                    self.check.classify(list(table.values()), self.check.expected)
            for duplicate in (True, False):
                table = deepcopy(self.check.declarations)
                row = table.pop(key)
                with self.subTest(key=key, duplicate=duplicate), self.assertRaises(ValueError):
                    self.check.classify([*table.values(), *([row, row] if duplicate else [])], self.check.expected)

    def test_missing_nested_and_capability_events(self):
        for needle in (b"::op_Equality\tenter", b"::IsNaN\treturn", b"::HalfToUInt16Bits\treturn",
                       b"::ExtractBiasedExponentFromBits\tenter", b"::ExtractTrailingSignificandFromBits\tenter",
                       b"UInt16::PopCount\tenter", b"BitOperations::PopCount\treturn",
                       b"::get_IsSupported\tservice", b"::<PopCount>g__SoftwareFallback"):
            data = repeat(self.check)
            data[-1].pop(next(i for i, row in enumerate(data[-1]) if needle in row))
            with self.subTest(needle=needle), self.assertRaises(ValueError):
                self.check.compare(*data)

    def test_retained_helpers_cannot_disappear_or_change_route(self):
        for key in HELPERS:
            site = next(s for s in self.check.sites if s.key == key)
            for i in (0, 1):
                data = repeat(self.check)
                pos = data[i].index(self.check.routes(site)[i])
                data[i][pos] = site.dispatch("20000", self.check.declarations[key]["tokens"])
                with self.subTest(key=key, stream=i), self.assertRaises(ValueError):
                    self.check.compare(*data)
            data = repeat(self.check)
            for stream in data[:2]:
                pos = stream.index(self.check.routes(site)[0])
                del stream[pos - 1:pos + 1]
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.check.compare(*data)

    def test_cumulative_streams_cannot_replace_the_helper_inventory(self):
        for facade, events, roots in ((False, 197, 70), (True, 857, 135)):
            batch = Combined(facade)
            data = repeat(batch)
            counts = batch.compare(*data)
            self.assertEqual(len(data[-1]), events)
            self.assertEqual(sum(int(row["direct"]) for row in batch.changes(counts)), roots)
            with self.assertRaises(ValueError):
                batch.classify([], counts)


if __name__ == "__main__":
    unittest.main()
