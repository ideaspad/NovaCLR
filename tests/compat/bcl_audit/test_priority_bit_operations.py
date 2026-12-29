"""Offline controls. Run python -B tests/compat/bcl_audit/test_priority_bit_operations.py."""
from collections import Counter
from dataclasses import replace
from hashlib import sha256
from pathlib import Path
import tempfile
import unittest

import priority_bit_operations as audit
from priority_product import CORE_SHA, LinkedFrame, signed
from test_priority_rotate import field, fragment as wrappers


# Expected public signatures and physical calls from the separate x64 probe.
SITES = (
    ("Bits64", "0600107F", "IL_003F", "0A002D83", "UInt64", "RotateLeft", "06002D07", "0000340B", ""),
    ("Bits64", "0600107F", "IL_0051", "0A002D84", "UInt64", "RotateRight", "06002D0A", "0000350B", ""),
    ("NativeBits", "06001080", "IL_004F", "0A002D8C", "UIntPtr", "RotateLeft", "06002D08", "00003419", "06002D07"),
    ("NativeBits", "06001080", "IL_0055", "0A002D8D", "UIntPtr", "RotateRight", "06002D0B", "00003519", "06002D0A"),
)


def fragment():
    _, left, old = wrappers()
    right = left.copy()
    new = old.copy()
    for entry, caller, offset, raw, _, method, token, _, child in SITES:
        entry = "Math21Cases::" + entry
        name = "System.Numerics.BitOperations::" + method
        call = f"{entry}\t{offset}\t28\t{raw}\t{entry}\t{caller}\n".encode()
        root = (entry, signed.IMAGE, caller, offset, raw, CORE_SHA, token, name)
        children = ()
        if child:
            leaf = (entry, CORE_SHA, token, "IL_0003", child, CORE_SHA, child, name)
            children = (LinkedFrame(leaf, "return", ()),)
        for i, line in enumerate(left):
            if line == call:
                right[i + 1] = f"{name}\t{offset}\t20000\t{token}\t{entry}\t{caller}\n".encode()
                new.append(LinkedFrame(root, "return", children))
    return left, right, old, new


def prior_table():
    for _, _, _, _, scalar, name, token, handler, _ in SITES:
        state = "NATIVE" if scalar == "UIntPtr" else "NATIVE+ORIGINAL"
        yield dict(signed.DECLARATION, type="System.Numerics.BitOperations", name=name,
                   signature=f"cc=00 arity=0 required=2 ({scalar},Int32)->{scalar}",
                   tokens=token, handler_ids="MathScalar/" + handler, before=state, after=state)


def wire(frames):
    return [("\t".join((*event.row, event.event)) + "\n").encode() for f in frames for event in f.events()]


class BitOperationsTests(unittest.TestCase):
    def setUp(self):
        self.left, self.right, self.old, self.new = fragment()

    def check(self, left=None, right=None, old=None, new=None):
        return audit.compare(self.left if left is None else left, self.right if right is None else right,
                             iter(self.old if old is None else old), iter(self.new if new is None else new))

    def test_public_calls_and_preserved_wrappers(self):
        counts = self.check()
        self.assertEqual((len(counts), counts.total()), (30, 150))
        self.assertEqual(len(self.new) - len(self.old), 20)
        self.assertEqual(len(wire(self.new)) - len(wire(self.old)), 60)
        self.assertEqual(sum(counts[s[3]] for s in SITES), 20)

    def test_dispatch_identity_count_and_order(self):
        for _, _, _, raw, _, _, token, handler, _ in SITES:
            idx = next(i for i, line in enumerate(self.left) if raw.encode() in line)
            old = self.left.copy()
            old[idx + 1] = old[idx + 1].replace(handler.encode(), b"00003409")
            self.assertRaises(ValueError, self.check, left=old)
            for wrong in (self.left[idx + 1], self.right[idx + 1].replace(b"20000", b"20001"),
                          self.right[idx + 1].replace(token.encode(), b"06002D06")):
                new = self.right.copy()
                new[idx + 1] = wrong
                self.assertRaises(ValueError, self.check, right=new)
        self.assertRaises(ValueError, self.check, right=self.right[:-1])
        self.assertRaises(ValueError, self.check, left=self.left[:-2], right=self.right[:-2])
        self.assertRaises(ValueError, self.check, left=self.left + self.left[-2:], right=self.right + self.right[-2:])
        self.assertRaises(ValueError, self.check, left=self.left[:-1], right=self.right[:-1])

    def test_nested_identity_and_outcome(self):
        root = self.new[-1]
        child, = root.children
        for bad in (replace(root, children=()), replace(root, children=(child, child)),
                    replace(root, outcome="unwind"), field(root, 1, CORE_SHA),
                    field(root, 4, "0A002D83"), field(root, 6, child.row[6])):
            self.assertRaises(ValueError, self.check, new=self.new[:-1] + [bad])
        for bad in (field(child, 3, "IL_0002"), field(child, 4, "06002D07"),
                    field(child, 5, signed.IMAGE), field(child, 6, "06002D08"),
                    field(child, 7, "System.UInt64::RotateRight"), replace(child, outcome="unwind")):
            self.assertRaises(ValueError, self.check, new=self.new[:-1] + [replace(root, children=(bad,))])
        self.assertRaises(ValueError, self.check, new=self.new[:-1])
        self.assertRaises(ValueError, self.check, new=self.new + [root])
        self.assertRaises(ValueError, self.check, new=self.new[:70] + self.new[75:] + self.new[70:75])

    def test_preserve_wrapper_and_neighboring_native_calls(self):
        self.assertRaises(ValueError, self.check, old=self.old[1:])
        self.assertRaises(ValueError, self.check, new=self.new[1:])
        for raw in ("0A003799", "0A00379A", "0A0037CF", "0A0037D0", "0A000593"):
            i = next(j for j, line in enumerate(self.right) if raw.encode() in line)
            forged = self.right.copy()
            forged[i + 1] = self.left[i + 1] if self.left[i + 1] != self.right[i + 1] else b"forged\n"
            self.assertRaises(ValueError, self.check, right=forged)
        unrelated = [b"unrelated\n"]
        self.assertRaises(ValueError, self.check, left=unrelated + self.left, right=[b"changed\n"] + self.right)

    def test_exact_managed_bytes(self):
        old = wire(self.old)
        new = wire(self.new)
        expected = sha256(b"".join(old)).hexdigest()
        self.assertEqual(len(list(audit.managed_lines(new, expected))), len(new))
        for bad in (new[:-1], new + new[-1:], new[1:], new[:-1] + [new[-1].replace(b"\n", b"\r\n")]):
            self.assertRaises(ValueError, list, audit.managed_lines(bad, expected))

    def test_four_transitions_but_only_two_new_il_declarations(self):
        table = list(prior_table())
        other = dict(table[0], module="Unrelated")
        table.append(other.copy())
        delta, tasks = audit.classify(table, self.check())
        self.assertEqual(table[-1], other)
        self.assertEqual(tasks["TOTAL"], Counter({"ORIGINAL": 4, "NATIVE+ORIGINAL": 1}))
        self.assertEqual(Counter(row["before"] for row in delta), {"NATIVE": 2, "NATIVE+ORIGINAL": 2})
        self.assertEqual([sum(int(row[k]) for row in delta) for k in ("direct", "nested", "prior_nested")],
                         [20, 10, 20])
        self.assertEqual({row["tokens"] for row in delta}, {site[6] for site in SITES})
        self.assertTrue(all(not row["handler_ids"] and row["after"] == "ORIGINAL" for row in delta))
        self.assertEqual(delta[0]["nested_sites"], "06002D08/IL_0003/06002D07/5")
        self.assertEqual(delta[2]["nested_sites"], "06002D0B/IL_0003/06002D0A/5")

    def test_declaration_identity_and_previous_state(self):
        counts = self.check()
        for key, value in (("after", "NATIVE"), ("handler_ids", "MathScalar/00003419"),
                           ("type", "System.UInt64"), ("signature", "bad"), ("name", "RotateRight")):
            table = list(prior_table())
            table[0][key] = value
            self.assertRaises(ValueError, audit.classify, table, counts)
        self.assertRaises(ValueError, audit.classify, list(prior_table())[:-1], counts)
        self.assertRaises(ValueError, audit.classify, list(prior_table()) * 2, counts)
        counts["0A002D83"] -= 1
        self.assertRaises(ValueError, audit.changes, counts)

    def test_unpinned_input_rejected_before_output(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            bad = folder / "bad.csv"
            bad.write_text("not a ledger\n", encoding="ascii")
            self.assertRaises(ValueError, audit.project, bad, self.check(), folder)
            self.assertEqual(list(folder.iterdir()), [bad])


if __name__ == "__main__":
    unittest.main()
