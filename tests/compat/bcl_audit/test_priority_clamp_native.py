"""Unit tests for paired observations, independent of the large NY5 captures."""
import unittest

from priority_clamp_native import CONTROLS, ClampNative


class ClampTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.batch = ClampNative()

    def setUp(self):
        self.left, self.right, self.events = [], [], []
        for site in self.batch.sites:
            old, new = self.batch.routes(site)
            call = site.dispatch("28", site.raw)
            for i in range(5):
                self.left += [call, old]
                self.right += [call, new]
                self.events.extend(self.batch.events(site, i))

    def compare(self, prior=()):
        return self.batch.check((self.left, prior), (self.right, self.events))

    def test_unchanged_wrappers(self):
        counts = self.compare()
        self.assertEqual(sum(n for k, n in counts.items() if k.key in CONTROLS), 10)
        changes = self.batch.changes(counts)
        self.assertEqual([(x["type"], x["tokens"], x["after"], x["direct"]) for x in changes], [
            ("System.Double", "06001288", "ORIGINAL", "5"),
            ("System.Single", "06001E10", "ORIGINAL", "5"),
        ])
        self.assertEqual(self.batch.edges(counts), {
            ("06001288", "IL_000D", "0600128B"): 5, ("06001288", "IL_0013", "0600128E"): 5,
            ("06001E10", "IL_000D", "06001E13"): 5, ("06001E10", "IL_0013", "06001E16"): 5,
        })

    def test_retained_or_crossed_route(self):
        for marker in (b"06001288", b"06001E10", b"00005E81", b"00005E84"):
            i = next(i for i, line in enumerate(self.right) if marker in line)
            saved = self.right[i]
            self.right[i] = self.left[i] if saved != self.left[i] else saved.replace(marker, b"00005E0D")
            with self.subTest(marker=marker), self.assertRaises(ValueError):
                self.compare()
            self.right[i] = saved

    def test_wrong_nested_owner_or_token(self):
        for src, dst in ((b"System.Double::MaxNative", b"System.Single::MaxNative"),
                         (b"0600128E", b"06001E16"), (b"IL_0013", b"IL_000D"),
                         (b"return", b"throw"), (b"enter", b"service")):
            i = next(i for i, line in enumerate(self.events) if src in line)
            saved = self.events[i]
            self.events[i] = saved.replace(src, dst)
            with self.subTest(marker=src), self.assertRaises(ValueError):
                self.compare()
            self.events[i] = saved

    def test_wrong_order_and_counts(self):
        self.events[1:5] = self.events[3:5] + self.events[1:3]
        with self.assertRaises(ValueError):
            self.compare()
        self.events[1:5] = self.events[3:5] + self.events[1:3]
        self.events.append(self.events[-1])
        with self.assertRaises(ValueError):
            self.compare()
        self.events.pop()
        with self.assertRaises(ValueError):
            self.compare(self.events[:1])
        self.left.extend(self.left[:2])
        self.right.extend(self.right[:2])
        with self.assertRaises(ValueError):
            self.compare()

    def test_prior_classification(self):
        table = [row.copy() for row in self.batch.declarations.values()]
        for label in ("ORIGINAL", "NATIVE+ORIGINAL"):
            bad = [dict(row, after=label) if row["type"] == "System.Double" else row.copy() for row in table]
            with self.subTest(label=label), self.assertRaises(ValueError):
                self.batch.classify(bad, self.batch.expected)


if __name__ == "__main__":
    unittest.main()
