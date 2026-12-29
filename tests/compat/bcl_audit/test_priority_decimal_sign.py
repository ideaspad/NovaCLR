"""Offline mutations for the fixed Priority batch 26 replay."""
from pathlib import Path
import tempfile
import unittest

import priority_decimal_sign as audit


def fragment():
    old, new, prior, current = [], [], [], []
    for site in audit.SITES:
        for x in audit.INPUTS:
            call = site.dispatch("28", site.raw)
            old.extend((call, site.dispatch("100C7", site.handler)))
            new.extend((call, site.dispatch("20000", site.token, site.owner + "::" + site.name)))
            current.extend(audit.events(site, x))
    # Retained Decimal.Abs root after the newly inserted trees.
    base = ("Decimal16Cases::Sign", audit.signed.IMAGE, "060006BB", "IL_0010",
            "0A0015BF", audit.CORE_SHA, "06000420", "System.Decimal::Abs")
    for kind in ("enter", "return"):
        prior.append(("\t".join((*base, kind)) + "\n").encode())
    current.extend(prior)
    control = b"System.Decimal::Abs\tIL_0010\t20000\t06000420\tDecimal16Cases::Sign\t060006BB\n"
    return old + [control], new + [control], prior, current


class DecimalReplay(unittest.TestCase):
    def test_counts_and_decimal_overloads(self):
        streams = fragment()
        counts = audit.compare(*streams)
        delta = audit.changes(counts)
        self.assertEqual(len(delta), 10)
        self.assertEqual(sum(int(row["direct"]) for row in delta), 50)
        self.assertEqual(sum(int(row["nested_count"]) for row in delta), 15)
        self.assertEqual({(r["name"], r["nested_target"], r["nested_site"])
                          for r in delta if r["type"] == "System.Math"},
                         {("Sign", "0600041C", "IL_0001"), ("Min", "0600041A", "IL_0002"),
                          ("Max", "06000418", "IL_0002")})
        self.assertEqual(sum(e.endswith(b"\tservice\n") for e in streams[3]), 42)

    def test_missing_duplicate_or_reordered_dispatch(self):
        old, new, prior, current = fragment()
        for before, after in ((old, old), (old, new[:-1]), (old[2:], new[2:]),
                              (old[:2] + old, new[:2] + new), (old[:-1], new[:-1])):
            self.assertRaises(ValueError, audit.compare, before, after, prior, current)
        for index, a, b in ((31, b"060003BD", b"060003E7"), (71, b"System.Math", b"System.Decimal"),
                            (91, b"06000689", b"0600041C"), (100, b"Abs", b"Bad")):
            self.assertIn(a, new[index])
            wrong = new.copy()
            wrong[index] = wrong[index].replace(a, b)
            self.assertRaises(ValueError, audit.compare, old, wrong, prior, current)
        for index in (0, 1, 11, 50, 71, 90):
            wrong = old.copy()
            wrong[index] = wrong[index].replace(b"IL_", b"XX_")
            self.assertRaises(ValueError, audit.compare, wrong, new, prior, current)

    def test_frame_origins_services_and_retained_rows(self):
        old, new, prior, current = fragment()
        for target in (b"0600041C", b"06000398", b"06000474", b"060077FE", b"06000699",
                       b"06001CD9", b"06008364", b"06000664", b"06000420"):
            index = next(i for i, line in enumerate(current) if line.split(b"\t")[6] == target)
            for column in range(9):
                parts = current[index].split(b"\t")
                parts[column] = b"unwind\n" if column == 8 else b"wrong"
                bad = current.copy()
                bad[index] = b"\t".join(parts)
                self.assertRaises(ValueError, audit.compare, old, new, prior, bad)
        for bad in (current[:-1], current + current[-1:], current[1:] + current[:1],
                    [current[0].replace(b"\n", b"\r\n"), *current[1:]]):
            self.assertRaises(ValueError, audit.compare, old, new, prior, bad)

    def test_equal_counts_wrong_branch_order(self):
        old, new, prior, current = fragment()
        start = [i for i, line in enumerate(current) if line.endswith(b"System.Math::Min\tenter\n")]
        short, long, end = start[:3]
        self.assertLess(long - short, end - long)
        swapped = current[:short] + current[long:end] + current[short:long] + current[end:]
        self.assertRaises(ValueError, audit.compare, old, new, prior, swapped)

    def test_declaration_scope_and_native_identity(self):
        def table():
            return [s.declaration() for s in audit.SITES]
        other = dict(table()[0], module="Other")
        records = table() + [other]
        _, tasks = audit.classify(records, audit.EXPECTED)
        self.assertEqual((tasks["TOTAL"]["ORIGINAL"], tasks["TOTAL"]["NATIVE"]), (10, 1))
        self.assertEqual(other["after"], "NATIVE")
        for i in range(10):
            for key in ("type", "module", "name", "signature", "assembly_identity", "tokens", "handler_ids", "after"):
                wrong = table()
                wrong[i][key] = "changed"
                self.assertRaises(ValueError, audit.classify, wrong, audit.EXPECTED)
            missing = table()
            missing.pop(i)
            self.assertRaises(ValueError, audit.classify, missing, audit.EXPECTED)
            self.assertRaises(ValueError, audit.classify, table() + [table()[i]], audit.EXPECTED)

    def test_unpinned_inputs_and_compact_forgery(self):
        with tempfile.TemporaryDirectory() as work:
            directory = Path(work)
            index = directory / "index.csv"
            index.write_bytes(b"changed")
            self.assertRaises(ValueError, audit.project, index, audit.EXPECTED, directory)
            self.assertEqual(list(directory.iterdir()), [index])
            delta = audit.changes(audit.EXPECTED)
            audit.ledger.write(directory / "changes.csv", list(delta[0]), delta)
            (directory / "outputs.sha256").write_bytes(b"changed")
            self.assertRaises(ValueError, audit.verify, directory)


if __name__ == "__main__":
    unittest.main()
