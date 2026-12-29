"""Regression tests for the batch 23 fixed Priority call sites."""
from collections import Counter
from pathlib import Path
from struct import pack
import tempfile
import unittest

import priority_magnitude as audit


def fragment():
    # Include an unchanged IL call between old and new root streams.
    entry = "Math21Cases::DoubleBounds"
    prefix = [entry, audit.signed.IMAGE, "06001082", "IL_0107", "0A002DB3",
              audit.CORE_SHA, "0600128F", "System.Double::MinNumber"]
    old = [b"Math21Cases::DoubleBounds\tIL_0107\t28\t0A002DB3\tMath21Cases::DoubleBounds\t06001082\n",
           b"System.Double::MinNumber\tIL_0107\t20000\t0600128F\tMath21Cases::DoubleBounds\t06001082\n"]
    prior = [("\t".join(prefix + [kind]) + "\n").encode() for kind in ("enter", "return")]
    new, current = old.copy(), prior.copy()
    for index, site in enumerate(audit.SITES):
        token, handler = audit.ROOTS[site.key]
        for x in (0.125, 0.15625, 0.34375, 0.125, 0.34375):
            nan = float("nan")
            pairs = [(x, -x), (-x, x)] + ([(x, nan), (nan, -x)] if index >= 8 else [(x, -0.25)] * 2)
            fmt = "<d" if "Double" in site.entry else "<f"
            bits = [int.from_bytes(pack(fmt, arg), "little") for arg in pairs[index % 4]]
            call = site.dispatch("28", site.raw)
            old.extend([call, site.dispatch("100E5", handler)])
            new.extend([call, site.dispatch("20000", token, site.target)])
            top = [site.entry, audit.signed.IMAGE, site.caller, site.offset, site.raw,
                   audit.CORE_SHA, token, site.target]
            children = audit.magnitude_children(site.entry, site.key, *bits)
            for row in [top + ["enter"], *children, top + ["return"]]:
                current.append(("\t".join(row) + "\n").encode())
    return old, new, prior, current


class MagnitudeTests(unittest.TestCase):
    def test_direct_sites_and_forwarding(self):
        old, new, prior, current = fragment()
        counts = audit.compare(old, new, prior, current)
        self.assertEqual((len(counts), counts.total()), (16, 80))
        kinds = Counter(line.rstrip().split(b"\t")[-1] for line in current[len(prior):])
        self.assertEqual(kinds, {b"enter": 850, b"return": 850, b"service": 360})
        changes = audit.changes(counts)
        self.assertEqual((len(changes), len({c["prior_handler"] for c in changes})), (12, 8))
        self.assertEqual(Counter(c["direct"] for c in changes), {"10": 4, "5": 8})
        self.assertEqual({c["tokens"]: c["nested_target"] for c in changes if c["nested_target"]},
                         {"060012A3": "0600067E", "060012A1": "06000670",
                          "06001E2B": "060006C0", "06001E29": "060006BE"})
        self.assertEqual(sum(int(c["nested_count"]) for c in changes), 20)
        row = next(c for c in changes if c["tokens"] == "0600067E")
        self.assertEqual(row["sites"], "060006FF/IL_0082/0A001666/5 060006FF/IL_00B7/0A001666/5")

    def test_changed_owner_width_or_operand(self):
        old, new, prior, current = fragment()
        for index, first, second in (
                (3, b"0600067E", b"060012A3"), (43, b"060006C0", b"0600067E"),
                (83, b"Double::", b"Math::"), (103, b"060012A4", b"060012A3"),
                (153, b"06001E2A", b"06001E2C"), (1, b"128F", b"128C")):
            damaged = new.copy()
            damaged[index] = damaged[index].replace(first, second)
            self.assertRaises(ValueError, audit.compare, old, damaged, prior, current)
        for index, first, second in ((2, b"0082", b"00B7"), (42, b"168E", b"168F"),
                                     (82, b"1082", b"1085"), (83, b"200D", b"200C")):
            before, after = old.copy(), new.copy()
            before[index] = before[index].replace(first, second)
            after[index] = after[index].replace(first, second)
            self.assertRaises(ValueError, audit.compare, before, after, prior, current)

    def test_visit_count_and_old_history(self):
        old, new, prior, current = fragment()
        for left, right in ((old, old), (old, new[:-1]), (old[:-2], new[:-2]), (old[:-1], new[:-1]),
                            (old + old[-2:], new + new[-2:])):
            self.assertRaises(ValueError, audit.compare, left, right, prior, current)
        for events in (current[:-1], current + current[-1:], current[1:], current[2:] + prior,
                       [prior[0].replace(b"\n", b"\r\n"), *current[1:]]):
            self.assertRaises(ValueError, audit.compare, old, new, prior, events)

    def test_incorrect_nested_identity_or_outcome(self):
        old, new, prior, current = fragment()
        for marker in (b"System.Math::MinMagnitude\tenter", b"\t060012A3\tIL_0002",
                       b"System.Single::IsNegative\treturn", b"\t2B000239\t",
                       b"System.Double::IsNaN\tenter", b"System.MathF::Abs\treturn"):
            index = next(i for i, row in enumerate(current) if marker in row)
            for field in range(9):
                damaged = current.copy()
                parts = damaged[index].split(b"\t")
                parts[field] = b"unwind\n" if field == 8 else b"wrong"
                damaged[index] = b"\t".join(parts)
                self.assertRaises(ValueError, audit.compare, old, new, prior, damaged)

    def test_same_counts_different_branch_or_service(self):
        old, new, prior, current = fragment()
        # The second and third visits at the same Math.MinMagnitude call
        # compare against -0.25 in opposite directions.
        roots = [i for i, row in enumerate(current) if b"\t060006FF\tIL_00B7\t" in row]
        a, b, c = roots[2], roots[4], roots[6]
        self.assertEqual(c - b, b - a + 2)
        reordered = current[:a] + current[b:c] + current[a:b] + current[c:]
        self.assertRaises(ValueError, audit.compare, old, new, prior, reordered)
        services = [i for i, row in enumerate(current) if row.endswith(b"\tservice\n")]
        i, j = services[:2]
        current[i], current[j] = current[j], current[i]
        self.assertRaises(ValueError, audit.compare, old, new, prior, current)

    def test_declaration_identity_not_shared_handler(self):
        def table():
            return [audit.declaration(key) for key in audit.ROOTS]

        foreign = dict(table()[0], module="Other")
        changes, tasks = audit.classify([*table(), foreign], audit.EXPECTED)
        self.assertEqual((len(changes), tasks["TOTAL"]["ORIGINAL"], foreign["after"]), (12, 12, "NATIVE"))
        for field in ("module", "assembly_identity", "tokens", "type", "name", "signature", "after", "handler_ids"):
            rows = table()
            rows[0][field] = "wrong"
            self.assertRaises(ValueError, audit.classify, rows, audit.EXPECTED)
        self.assertRaises(ValueError, audit.classify, table()[1:], audit.EXPECTED)
        self.assertRaises(ValueError, audit.classify, [*table(), table()[0]], audit.EXPECTED)
        swapped = table()
        swapped[0]["tokens"], swapped[4]["tokens"] = swapped[4]["tokens"], swapped[0]["tokens"]
        self.assertRaises(ValueError, audit.classify, swapped, audit.EXPECTED)

    def test_untrusted_index_and_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            index = folder / "index.csv"
            index.write_bytes(b"untrusted")
            self.assertRaises(ValueError, audit.project, index, audit.EXPECTED, folder)
            self.assertEqual(list(folder.iterdir()), [index])
            changes = audit.changes(audit.EXPECTED)
            audit.ledger.write(folder / "changes.csv", list(changes[0]), changes)
            (folder / "outputs.sha256").write_bytes(b"untrusted\n")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
