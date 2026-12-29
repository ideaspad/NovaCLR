"""Check the batch-nineteen replay logic with small, independent fragments.

Run python -B tests/compat/bcl_audit/test_priority_readonly.py at the checkout root.
The synthetic fragments below do not establish host execution.
"""
from collections import Counter
from pathlib import Path
import tempfile
import unittest

import priority_readonly as audit
from priority_product import PRODUCTS


def fragment():
    left, right, events = [], [], []
    source = audit.signed.IMAGE
    core = audit.CORE_SHA
    for entry, method, site, raw, tag, result in (
            ("BinaryCases::Slice", "022A", "006A", "061F", "00020000", "length"),
            ("BinaryCases::Slice", "022A", "0072", "0620", "00020000", "native"),
            ("BigInteger32Cases::ByteOutput", "021B", "00A0", "05EA", "000D0000", "native"),
            ("StaticByteSpan27Cases::Bounds", "1848", "0010", "067B", "000D0000", "item"),
            ("StaticByteSpan27Cases::Bounds", "1848", "0010", "067B", "000D0000", "item"),
            ("StaticByteSpan27Cases::Bounds", "1848", "0010", "067B", "000D0000", "fault")):
        offset, caller, operand = "IL_" + site, "0600" + method, "0A00" + raw
        call = f"{entry}\t{offset}\t28\t{operand}\t{entry}\t{caller}\n".encode()
        old = f"{entry}\t{offset}\t10087\t{tag}\t{entry}\t{caller}\n".encode()
        left.extend([call, old])
        if result == "native":
            right.extend([call, old])
            continue
        name, token = ("Length", "06001CDA") if result == "length" else ("Item", "06001CD9")
        target = "System.ReadOnlySpan`1::get_" + name
        opcode = "20001" if result == "fault" else "20000"
        right.extend([call, f"{target}\t{offset}\t{opcode}\t{token}\t{entry}\t{caller}\n".encode()])
        frame = (entry, source, caller, offset, operand, core, token, target)
        events.append((*frame, "enter"))
        if result == "item":
            events.append((entry, core, token, "IL_0016", "2B0004B3", core, "06008364",
                           "System.Runtime.CompilerServices.Unsafe::Add", "service"))
        elif result == "fault":
            helper = "System.ThrowHelper::ThrowIndexOutOfRangeException"
            edge = (entry, core, token, "IL_0009", "06002449", core, "06002449", helper)
            events.extend([(*edge, "enter"),
                           (entry, core, "06002449", "IL_0000", "060015B8", core, "060015B8",
                            "System.IndexOutOfRangeException::.ctor", "service"),
                           (entry, core, "06002449", "IL_0005", "00000000", core, "06002449", helper, "throw"),
                           (*edge, "unwind")])
        events.append((*frame, "unwind" if result == "fault" else "return"))
    return left, right, [("\t".join(row) + "\n").encode() for row in events]


class ReadonlyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.all_calls = audit.inventory()
        cls.calls = {call: cls.all_calls[call] for call in fragment()[0][::2]}

    def test_readonly_bytes_and_writable_controls(self):
        old, new, events = fragment()
        hits, bounds = audit.compare(old, new, (), events, self.calls)
        self.assertEqual({status: sum(n for (site, k), n in hits.items() if status == k)
                          for status in ("native", "return", "unwind")}, {"native": 2, "return": 3, "unwind": 1})
        # A site can return or throw. Equal totals do not imply equal ordering.
        self.assertEqual(bounds, {("06001848", "IL_0010"): 3})
        self.assertRaises(ValueError, audit.compare, old, new[:8] + new[10:] + new[8:10], (),
                          events[:5] + events[8:] + events[5:8], self.calls)
        for before, after in ((old, old), (old, new[:-1]), (old[:-1], new[:-1]),
                              (old[2:], new[2:]), (old[:-2], new[:-2])):
            self.assertRaises(ValueError, audit.compare, before, after, (), events, self.calls)

    def test_getter_identity_and_controls(self):
        old, new, events = fragment()
        for index, source, other in ((0, b"061F", b"0620"), (1, b"1CDA", b"1CD9"),
                                     (1, b"20000", b"20001"), (3, b"10087", b"20000"),
                                     (5, b"000D0000", b"00020000"), (7, b"1848", b"1849"),
                                     (11, b"20001", b"20000")):
            changed = new.copy()
            changed[index] = changed[index].replace(source, other)
            self.assertRaises(ValueError, audit.compare, old, changed, (), events, self.calls)
        for index in (1, 3, 5, 7, 9, 11):
            changed = old.copy()
            changed[index] = changed[index].replace(b"10087", b"100AC")
            self.assertRaises(ValueError, audit.compare, changed, new, (), events, self.calls)

    def test_service_throw_and_unwind(self):
        old, new, events = fragment()
        for i, event in enumerate(events):
            for field in range(9):
                cells = event.split(b"\t")
                cells[field] = b"bad"
                bad = events[:i] + [b"\t".join(cells)] + events[i + 1:]
                self.assertRaises(ValueError, audit.compare, old, new, (), bad, self.calls)
        for bad in (events[1:], events[:-1], events + events[-1:],
                    events[:11] + [events[12], events[11], events[13]]):
            self.assertRaises(ValueError, audit.compare, old, new, (), bad, self.calls)

    def test_old_managed_subtree_physical_order(self):
        old, new, events = fragment()
        product = PRODUCTS[0]
        dispatch = product.dispatch("20000", product.token, product.owner + "::BigMul")
        previous = [("\t".join((*event.row, event.event)) + "\n").encode()
                    for event in product.frame().events()]
        old.insert(4, dispatch)
        new.insert(4, dispatch)
        current = events[:2] + previous + events[2:]
        audit.compare(old, new, previous, current, self.calls)
        for changed in (previous + events, events + previous, events,
                        events[:2] + [x.replace(b"\n", b"\r\n") for x in previous] + events[2:]):
            self.assertRaises(ValueError, audit.compare, old, new, previous, changed, self.calls)
        self.assertRaises(ValueError, audit.compare, old, new, previous[:-1], current, self.calls)

    def visits(self):
        calls = {call.site[3]: call for call in self.all_calls.values()}
        return Counter({(calls["0A00" + raw], status): n for raw, status, n in (
            ("067B", "return", 1822), ("067B", "unwind", 23), ("061F", "return", 1930),
            ("05EA", "native", 2102), ("0620", "native", 852), ("00D9", "return", 495),
            ("098E", "return", 1843), ("30E9", "native", 65), ("30F0", "native", 20),
            ("3C76", "native", 60), ("3C6F", "native", 30), ("46C8", "native", 5),
            ("46D7", "native", 5), ("524E", "native", 40))})

    def test_projection_preserves_mixed_and_other_modules(self):
        table = [audit.declaration(token) for token in audit.PROPERTIES]
        foreign = dict(table[1], module="Other")
        table.append(foreign)
        delta, totals = audit.classify(table, self.visits())
        self.assertEqual(totals["TOTAL"], {"NATIVE": 3, "ORIGINAL": 1, "NATIVE+ORIGINAL": 1})
        self.assertEqual(foreign["after"], "NATIVE")
        self.assertEqual([r["tokens"] for r in delta], ["06001CD9", "06001CDA"])
        self.assertEqual([r["events"] for r in delta], ["5604", "3860"])
        self.assertEqual([r["physical_sites"] for r in delta], ["1", "1"])
        self.assertEqual(delta[0]["handler_ids"], "MemoryStatistics/00000011 ReferenceSpan/00000007 "
                         "SingleBuffer/00000004 TaskSpan/00000006")
        self.assertEqual(delta[1]["handler_ids"], "")

    def test_projection_rejects_bad_receivers_and_controls(self):
        def table():
            return [audit.declaration(token) for token in audit.PROPERTIES]

        for key in ("signature", "after", "handler_ids", "type", "tokens", "assembly_identity"):
            for i in range(4):
                bad = table()
                bad[i][key] = "wrong"
                self.assertRaises(ValueError, audit.classify, bad, self.visits())
        for bad in (table()[1:], table() + table()[:1]):
            self.assertRaises(ValueError, audit.classify, bad, self.visits())
        for call in self.visits():
            bad = self.visits()
            bad[call] += 1
            self.assertRaises(ValueError, audit.classify, table(), bad)
        visits = self.visits()
        by_raw = {site.site[3]: (site, k) for site, k in visits}
        visits[by_raw["0A003C6F"]] += visits.pop(by_raw["0A00524E"])
        self.assertRaises(ValueError, audit.classify, table(), visits)

    def test_manifest_cannot_certify_substituted_files(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            manifest = folder / "outputs.sha256"
            manifest.write_text("", encoding="utf8")
            self.assertRaises(ValueError, audit.verify, folder)
            manifest.write_text("".join(f"{sha}  {name}\n" for name, sha in audit.OUTPUTS.items()),
                                encoding="utf8")
            for name in audit.OUTPUTS:
                (folder / name).write_bytes(b"unrelated\n")
            self.assertRaises(ValueError, audit.verify, folder)


if __name__ == "__main__":
    unittest.main()
