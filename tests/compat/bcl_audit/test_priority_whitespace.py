"""Run python -B tests/compat/bcl_audit/test_priority_whitespace.py from the repository root.

Synthetic rows test replay invariants only. They do not replace either capture.
"""
from collections import Counter
from pathlib import Path
import tempfile
import unittest

import priority_whitespace as audit
from priority_product import CORE_SHA


def records():
    return [audit.declaration(token) for token in (audit.CHAR, audit.STRING)]


def counts():
    return (Counter({"06000E3A": 50, "06000E6B": 50, "latin1": 26, "unicode": 24}),
            Counter(enter=518, **{"return": 518, "service": 146}))


def fragment():
    before, after, events = [], [], []
    for owner, method, il, ref, move in (
            ("Scalars", "0600034E", "IL_00DF", "0A000975", False),
            ("Units", "0600034D", "IL_00D9", "0A000966", True)):
        entry = "CharCases::" + owner
        site = f"{entry}\t{il}\t28\t{ref}\t{entry}\t{method}\n".encode()
        native = f"{entry}\t{il}\t1005E\t00000019\t{entry}\t{method}\n".encode()
        dispatch = f"System.Char::IsWhiteSpace\t{il}\t20000\t06000E3A\t{entry}\t{method}\n".encode()
        for unit in audit.UNITS:
            before.extend([site, native])
            after.extend([site, dispatch if move else native])
            if move:
                rows = audit.whitespace_events(entry, method, il, ref, audit.signed.IMAGE, unit)
                events.extend(audit.wire(row) for row in rows)
    return before, after, [], events


class Replay(unittest.TestCase):
    def test_physical_identity(self):
        audit.inventory()
        self.assertEqual(len(audit.UNITS), 50)
        self.assertEqual(audit.UNITS[6:9], (0x2028, 0x2029, 0x3000))
        self.assertEqual(audit.UNITS[34:38], (0xD800, 65, 0xDFFF, 0xD801))
        self.assertEqual(audit.compare(*fragment()), counts())

    def test_wrong_overload_same_operation(self):
        old, new, prior, events = fragment()
        new[1], new[101] = new[101], new[1]
        self.assertRaises(ValueError, audit.compare, old, new, prior, events)

    def test_incorrect_legacy_handler(self):
        old, new, prior, events = fragment()
        old[101] = old[101].replace(b"00000019", b"00000018")
        self.assertRaises(ValueError, audit.compare, old, new, prior, events)

    def test_wrong_member_ref_in_both_streams(self):
        old, new, prior, events = fragment()
        old[100] = new[100] = old[100].replace(b"0A000966", b"0A000975")
        self.assertRaises(ValueError, audit.compare, old, new, prior, events)

    def test_count_preserving_branch_exchange(self):
        old, new, prior, events = fragment()
        # Input zero contains six Latin1 code units then three Unicode separators.
        swapped = events[90:123] + events[15:90] + events[:15] + events[123:]
        self.assertEqual(Counter(events), Counter(swapped))
        self.assertRaises(ValueError, audit.compare, old, new, prior, swapped)

    def test_service_signature_and_operand(self):
        for source, replacement in ((b"2B00022E", b"2B000033"), (b"06008379", b"06008367"),
                                    (b"service", b"return"), (b"IL_0038", b"IL_0039"),
                                    (CORE_SHA.encode(), audit.signed.IMAGE.encode())):
            old, new, prior, events = fragment()
            i = next(j for j, event in enumerate(events) if b"Unsafe::ReadUnaligned" in event)
            corrupted = events[i].replace(source, replacement, 1)
            self.assertNotEqual(corrupted, events[i])
            events[i] = corrupted
            self.assertRaises(ValueError, audit.compare, old, new, prior, events)

    def test_no_unmatched_output_or_missing_visits(self):
        old, new, prior, events = fragment()
        self.assertRaises(ValueError, audit.compare, old, new, prior, events + events[:1])
        self.assertRaises(ValueError, audit.compare, old, new, prior, events[:-1])
        self.assertRaises(ValueError, audit.compare, old[2:], new[2:], prior, events)
        self.assertRaises(ValueError, audit.compare, old, new[:-1], prior, events)
        self.assertRaises(ValueError, audit.compare, old + [old[1]], new + [new[1]], prior, events)

    def test_unrelated_dispatch_and_existing_frames(self):
        old, new, _, events = fragment()
        old.insert(0, b"old\n")
        new.insert(0, b"changed\n")
        self.assertRaises(ValueError, audit.compare, old, new, (), events)
        existing = b"X\tIL_0002\t20000\t06000E18\tE\t06000001\n"
        old[0] = new[0] = existing
        root = events[:1] + events[14:15]
        self.assertEqual(audit.compare(old, new, root, root + events), counts())
        self.assertRaises(ValueError, audit.compare, old, new, root, root[::-1] + events)

    def test_one_declaration_and_retained_alias(self):
        rows = records()
        rows.append(dict(rows[0], module="Different"))
        changed, tasks = audit.classify(rows, counts())
        self.assertEqual(len(changed), 1)
        self.assertEqual((changed[0]["helper_entries"], changed[0]["services"]), ("468", "146"))
        self.assertEqual((rows[0]["after"], rows[0]["handler_ids"]), ("ORIGINAL", ""))
        self.assertEqual(rows[1]["handler_ids"], "Char/00000019")
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 2, "ORIGINAL": 1})

    def test_duplicate_missing_or_substituted_declarations(self):
        for field in ("signature", "type", "tokens", "assembly_identity", "handler_ids", "after"):
            rows = records()
            rows[1][field] = "changed"
            self.assertRaises(ValueError, audit.classify, rows, counts())
        self.assertRaises(ValueError, audit.classify, records() + records()[:1], counts())
        self.assertRaises(ValueError, audit.classify, records()[:1], counts())

    def test_projection_rechecks_counts(self):
        for key in ("unicode", "latin1", audit.STRING, audit.CHAR):
            visits, events = counts()
            visits[key] += 1
            self.assertRaises(ValueError, audit.classify, records(), (visits, events))
        visits, events = counts()
        events["unwind"] = 0
        self.assertRaises(ValueError, audit.classify, records(), (visits, events))

    def test_compact_invalid_inputs(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            manifest = folder / "outputs.sha256"
            manifest.write_bytes(b"wrong\n")
            self.assertRaises(ValueError, audit.verify, folder)
            manifest.write_bytes("".join(f"{v}  {k}\n" for k, v in audit.OUTPUTS.items()).encode())
            (folder / "by-task.csv").write_bytes(b"wrong\n")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
