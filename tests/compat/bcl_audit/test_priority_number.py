"""Synthetic negative controls for the batch 21 checker, not runtime evidence."""
from pathlib import Path
import tempfile
import unittest

import priority_number as audit
from test_priority_extrema import fragment as earlier


def fragment():
    # Reuse the independent batch 18 control sites and its retained events.
    _, old, prior = earlier()
    current = prior[:20]
    new = old.copy()
    for offset, scalar, caller, il, operand, token, method, child in (
            (30, "Double", "1082", "0127", "2DB4", "128C", "MaxNumber", "120D"),
            (40, "Double", "1082", "0107", "2DB3", "128F", "MinNumber", "120D"),
            (80, "Single", "1085", "00E7", "2DF4", "1E14", "MaxNumber", "1D95"),
            (90, "Single", "1085", "00CF", "2DF3", "1E17", "MinNumber", "1D95")):
        if offset == 80:
            current.extend(prior[20:])
        entry = f"Math21Cases::{scalar}Bounds"
        name = f"System.{scalar}::{method}"
        root = (entry, audit.signed.IMAGE, "0600" + caller, "IL_" + il, "0A00" + operand,
                audit.CORE_SHA, "0600" + token, name)
        nested = (entry, audit.CORE_SHA, "0600" + token, "IL_0005", "0600" + child,
                  audit.CORE_SHA, "0600" + child, f"System.{scalar}::IsNaN")
        for visit in range(offset + 1, offset + 10, 2):
            new[visit] = f"{name}\tIL_{il}\t20000\t0600{token}\t{entry}\t0600{caller}\n".encode()
            for fields, kind in ((root, "enter"), (nested, "enter"), (nested, "return"), (root, "return")):
                current.append(("\t".join((*fields, kind)) + "\n").encode())
    return old, new, prior, current


class NumberTests(unittest.TestCase):
    def test_fixed_roots_and_deduplicated_children(self):
        old, new, prior, events = fragment()
        counts = audit.compare(old, new, prior, events)
        self.assertEqual((counts.total(), len(events) - len(prior)), (50, 80))
        delta = audit.changes(counts)
        self.assertEqual([r["tokens"] for r in delta], ["0600128C", "0600128F", "06001E14", "06001E17"])
        self.assertEqual([r["nested_target"] for r in delta], ["0600120D"] * 2 + ["06001D95"] * 2)
        self.assertTrue(all(r["direct"] == r["nested_count"] == "5" and r["nested_site"] == "IL_0005"
                            for r in delta))
        for left, right in ((old, old), (old, new[:-1]), (old[:-2], new[:-2]),
                            (old + old[-2:], new + new[-2:]), (old[:-1], new[:-1])):
            self.assertRaises(ValueError, audit.compare, left, right, prior, events)

    def test_wrong_width_target_site_or_retained_route(self):
        old, new, prior, events = fragment()
        for position, source, other in (
                (1, b"128B", b"128E"), (21, b"5E0D", b"5E0C"), (31, b"128C", b"1E14"),
                (41, b"128F", b"128C"), (51, b"1E13", b"1E16"), (71, b"5E0C", b"5E0D"),
                (81, b"1E14", b"128C"), (91, b"1E17", b"1E14")):
            damaged = new.copy()
            damaged[position] = damaged[position].replace(source, other)
            self.assertRaises(ValueError, audit.compare, old, damaged, prior, events)
        for position, source, other in ((30, b"0127", b"0107"), (30, b"1082", b"1085"),
                                        (31, b"440D", b"440C"), (80, b"2DF4", b"2DF3")):
            before, after = old.copy(), new.copy()
            before[position] = before[position].replace(source, other)
            after[position] = after[position].replace(source, other)
            self.assertRaises(ValueError, audit.compare, before, after, prior, events)

    def test_event_identity_and_pairing(self):
        old, new, prior, events = fragment()
        for index in (20, 21, 22, 23, 81, 102):
            for field in range(9):
                damaged = events.copy()
                parts = damaged[index].split(b"\t")
                parts[field] = b"unwind\n" if field == 8 else b"wrong"
                damaged[index] = b"\t".join(parts)
                self.assertRaises(ValueError, audit.compare, old, new, prior, damaged)
        # Retain exact row counts while moving, repeating or exchanging trees.
        for broken in (events[:20] + events[40:60] + events[20:40] + events[60:],
                       events[:20] + events[40:60] * 2 + events[60:],
                       events[:20] + events[60:80] + events[20:60] + events[80:],
                       events[:-1], events + events[-1:],
                       [events[0].replace(b"\n", b"\r\n"), *events[1:]]):
            self.assertRaises(ValueError, audit.compare, old, new, prior, broken)
        swapped = events.copy()
        swapped[21:23], swapped[41:43] = swapped[41:43], swapped[21:23]
        self.assertRaises(ValueError, audit.compare, old, new, prior, swapped)
        self.assertRaises(ValueError, audit.compare, old, new, prior[:-1], events)

    def test_validate_controls_and_prior_frame_even_when_both_traces_match(self):
        old, new, prior, events = fragment()
        old[21] = new[21] = old[21].replace(b"5E0D", b"5E0C")
        self.assertRaises(ValueError, audit.compare, old, new, prior, events)
        old, new, prior, events = fragment()
        for rows in (prior, events):
            rows[:2] = rows[10:12]
        self.assertRaises(ValueError, audit.compare, old, new, prior, events)

    def test_full_declarations_and_module_scope(self):
        table = list(audit.declarations())
        foreign = dict(table[6], module="Foreign")
        table.append(foreign)
        delta, tasks = audit.classify(table, audit.EXPECTED)
        self.assertEqual((len(delta), tasks["TOTAL"]["ORIGINAL"], tasks["TOTAL"]["NATIVE"]), (4, 10, 3))
        self.assertEqual(foreign["after"], "NATIVE")
        for index in (0, 4, 6, 10, 11):
            for field in ("type", "name", "module", "tokens", "assembly_identity", "after", "signature", "handler_ids"):
                bad = list(audit.declarations())
                bad[index][field] = "mismatch"
                self.assertRaises(ValueError, audit.classify, bad, audit.EXPECTED)
            missing = list(audit.declarations())
            missing.pop(index)
            self.assertRaises(ValueError, audit.classify, missing, audit.EXPECTED)
            duplicate = list(audit.declarations())
            duplicate.append(duplicate[index].copy())
            self.assertRaises(ValueError, audit.classify, duplicate, audit.EXPECTED)

    def test_reject_unpinned_inputs_and_changed_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            index = directory / "index.csv"
            index.write_bytes(b"not a declaration ledger")
            self.assertRaises(ValueError, audit.project, index, audit.EXPECTED, directory)
            self.assertEqual(list(directory.iterdir()), [index])
            rows = audit.changes(audit.EXPECTED)
            audit.ledger.write(directory / "changes.csv", list(rows[0]), rows)
            (directory / "outputs.sha256").write_bytes(b"unverified\n")
            self.assertRaises(ValueError, audit.verify, directory)


if __name__ == "__main__":
    unittest.main()
