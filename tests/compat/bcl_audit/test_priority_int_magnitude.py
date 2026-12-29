"""Offline controls for Priority batch 22. Run from the checkout root."""
from collections import Counter
from pathlib import Path
import tempfile
import unittest

import priority_int_magnitude as audit
from priority_product import CORE_SHA, signed


# Independent descriptions of the signed probe sites, grouped by declaration.
# The last two columns identify an extra Extremes call and its optional helper.
METHODS = """SByte MaxMagnitude 06001353 006B 0A00375E 00001F04 06001D66 - -
SByte MinMagnitude 06001353 0076 0A00375F 00002004 06001D68 008C 06001D5D
Int16 MaxMagnitude 06001357 006B 0A003780 00001F06 06001632 0095 06001629
Int16 MinMagnitude 06001357 0076 0A003781 00002006 06001634 - -
Int32 MaxMagnitude 0600135B 0069 0A0037A2 00001F08 060016C4 00A9 -
Int32 MinMagnitude 0600135B 0074 0A0037A3 00002008 060016C6 - -
Int64 MaxMagnitude 0600135F 007C 0A0037C4 00001F0A 06001756 - -
Int64 MinMagnitude 0600135F 0088 0A0037C5 0000200A 06001758 00BF -
IntPtr MaxMagnitude 06001293 0006 0A0035C6 00000018 060018A4 - -
IntPtr MinMagnitude 06001293 000F 0A0035C7 0000001A 060018A6 - -"""


def fragment():
    left, right, events, table = [], [], [], []
    for raw in METHODS.splitlines():
        scalar, method, source, offset, operand, handler, token, extra, child = raw.split()
        control = scalar == "IntPtr"
        suffix = "NativeInteger/" if control else "MathScalar/"
        table.append(dict(signed.DECLARATION, task="TASK-026" if control else "TASK-034",
                          type="System." + scalar, name=method, tokens=token, handler_ids=suffix + handler,
                          signature=f"cc=00 arity=0 required=2 ({scalar},{scalar})->{scalar}"))
        if child != "-":
            table.append(dict(signed.DECLARATION, type="System." + scalar, name="IsNegative", tokens=child,
                              before="ORIGINAL", after="ORIGINAL", handler_ids="",
                              signature=f"cc=00 arity=0 required=1 ({scalar})->Boolean"))
        owner = "NativeIntegerCases::Magnitudes" if control else "Numeric23Cases::Compare" + scalar
        for entry, caller, site in ((owner, source, offset), ("Numeric23Cases::Extremes", "06001362", extra)):
            if site == "-":
                continue
            call = f"{entry}\tIL_{site}\t28\t{operand}\t{entry}\t{caller}\n".encode()
            op = "10057" if control else "100E5"
            native = f"{entry}\tIL_{site}\t{op}\t{handler}\t{entry}\t{caller}\n".encode()
            left.extend([call, native] * 5)
            if control:
                right.extend([call, native] * 5)
                continue
            target = "System." + scalar + "::" + method
            managed = f"{target}\tIL_{site}\t20000\t{token}\t{entry}\t{caller}\n".encode()
            right.extend([call, managed] * 5)
            root = f"{entry}\t{signed.IMAGE}\t{caller}\tIL_{site}\t{operand}\t{CORE_SHA}\t{token}\t{target}"
            chain = [root]
            if caller == "06001362" and child != "-":
                chain.append(f"{entry}\t{CORE_SHA}\t{token}\tIL_002B\t{child}\t{CORE_SHA}\t{child}"
                             f"\tSystem.{scalar}::IsNegative")
            events.extend(([f"{line}\tenter\n".encode() for line in chain] +
                           [f"{line}\treturn\n".encode() for line in reversed(chain)]) * 5)
    return left, right, events, table


class MagnitudeTests(unittest.TestCase):
    def setUp(self):
        self.old, self.new, self.events, self.table = fragment()

    def check(self, old=None, new=None, events=None, prior=()):
        return audit.compare(self.old if old is None else old, self.new if new is None else new,
                             prior, self.events if events is None else events)

    def test_exact_event_count(self):
        counts = self.check()
        self.assertEqual((len(counts), counts.total(), len(self.events)), (14, 70, 140))
        self.assertEqual(sum(count for site, count in counts.items() if site.child), 10)
        self.assertEqual(sum(count for site, count in counts.items() if not site.moved), 10)

    def test_unchanged_dispatch_and_wrong_handlers(self):
        self.assertRaises(ValueError, self.check, new=self.old, events=[])
        for i in range(1, 120, 10):
            bad = self.old.copy()
            bad[i] = bad[i].replace(b"100E5", b"10057")
            self.assertRaises(ValueError, self.check, old=bad)
            for fake in (self.old[i], self.new[i].replace(b"20000", b"20001"), self.new[(i + 10) % 120]):
                bad = self.new.copy()
                bad[i] = fake
                self.assertRaises(ValueError, self.check, new=bad)

    def test_intptr_and_unrelated_dispatch(self):
        for i in (-1, -11):
            bad = self.new.copy()
            bad[i] = self.new[1]
            self.assertRaises(ValueError, self.check, new=bad)
        self.assertRaises(ValueError, self.check, old=[b"before\n"] + self.old, new=[b"after\n"] + self.new)
        self.assertRaises(ValueError, self.check, old=self.old[:-2], new=self.new[:-2])
        self.assertRaises(ValueError, self.check, old=self.old + self.old[-2:], new=self.new + self.new[-2:])
        self.assertRaises(ValueError, self.check, new=self.new[:-1])
        self.assertRaises(ValueError, self.check, old=self.old[:-1], new=self.new[:-1])

    def test_ties_require_matching_helper_and_caller(self):
        for token, swap in ((b"06001D5D", b"06001629"), (b"06001629", b"06001D5D")):
            i = next(i for i, event in enumerate(self.events) if token in event)
            event = self.events[i]
            for fake in (event.replace(token, swap), event.replace(b"IL_002B", b"IL_0029"),
                         event.replace(b"IsNegative", b"IsPositive"), event.replace(b"enter", b"return"),
                         event.replace(CORE_SHA.encode(), signed.IMAGE.encode()), self.events[i - 1]):
                changed = self.events.copy()
                changed[i] = fake
                self.assertRaises(ValueError, self.check, events=changed)
            self.assertRaises(ValueError, self.check, events=self.events[:i] + self.events[i + 2:])
            # Move the child to Compare on the very same MemberRef.
            moved = self.events.copy()
            pair = moved[i:i + 2]
            del moved[i:i + 2]
            moved[i - 10:i - 10] = pair
            self.assertRaises(ValueError, self.check, events=moved)

    def test_root_shape_and_wire_bytes(self):
        for event in (self.events[0].replace(b"enter\n", b"enter\r\n"),
                      self.events[0].replace(b"06001353", b"06001362"),
                      self.events[0].replace(b"0A00375E", b"0A00375F"),
                      self.events[0].replace(b"MaxMagnitude", b"MinMagnitude")):
            self.assertRaises(ValueError, self.check, events=[event] + self.events[1:])
        self.assertRaises(ValueError, self.check, events=self.events[2:])
        self.assertRaises(ValueError, self.check, events=self.events + self.events[:2])

    def test_prior_root_preserved_in_place(self):
        prior = [line.replace(b"MaxMagnitude", b"Unrelated") for line in self.events[:2]]
        old = self.new[1].replace(b"MaxMagnitude", b"Unrelated")
        self.assertEqual(self.check([old] + self.old, [old] + self.new, prior + self.events, prior), self.check())
        self.assertRaises(ValueError, self.check, [old] + self.old, [old] + self.new, self.events + prior, prior)
        self.assertRaises(ValueError, self.check, [old] + self.old, [old] + self.new, prior + self.events, ())

    def test_deduplicate_memberrefs_without_promoting_helpers(self):
        unrelated = dict(self.table[0], module="Another.Assembly")
        self.table.append(unrelated.copy())
        delta, tasks = audit.classify(self.table, self.check())
        self.assertEqual(tasks["TOTAL"], Counter({"ORIGINAL": 10, "NATIVE": 3}))
        self.assertEqual(self.table[-1], unrelated)
        self.assertEqual(len(delta), 8)
        self.assertEqual(Counter(d["direct"] for d in delta), {"10": 4, "5": 4})
        self.assertEqual({d["nested_target"] for d in delta if d["nested_target"]}, {"06001629", "06001D5D"})
        self.assertEqual(sum(int(d["nested_count"]) for d in delta), 10)
        self.assertEqual(delta[0]["nested_callers"], "06001362/IL_0095/0A003780/5")
        self.assertTrue(all(d["after"] == "ORIGINAL" and not d["handler_ids"] for d in delta))

    def test_wrong_or_missing_declaration(self):
        counts = self.check()
        for row in self.table:
            bad = [dict(item, handler_ids="wrong") if item == row else item.copy() for item in self.table]
            self.assertRaises(ValueError, audit.classify, bad, counts)
            self.assertRaises(ValueError, audit.classify, [item.copy() for item in self.table if item != row], counts)
        self.assertRaises(ValueError, audit.classify, [d.copy() for d in self.table * 2], counts)
        counts.pop(next(iter(counts)))
        self.assertRaises(ValueError, audit.changes, counts)

    def test_unpinned_index_not_written(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            bad = folder / "input.csv"
            bad.write_text("wrong", encoding="ascii")
            self.assertRaises(ValueError, audit.project, bad, self.check(), folder)
            self.assertEqual(list(folder.iterdir()), [bad])


if __name__ == "__main__":
    unittest.main()
