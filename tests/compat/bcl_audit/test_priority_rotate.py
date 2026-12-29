"""Batch seventeen controls. Run python -B tests/compat/bcl_audit/test_priority_rotate.py.

These compact fragments use the previous Priority call sites and the .NET
10.0.14 CoreLib identities. They test the checker independently of host output.
"""
from dataclasses import replace
from hashlib import sha256
from pathlib import Path
import tempfile
import unittest

import priority_rotate as audit
from priority_rotate import CORE_SHA, LinkedFrame, signed


ROTATIONS = """Byte 06001354 IL_0051 0A003769 00003405 RotateLeft 06000DA8 -
Byte 06001354 IL_005B 0A00376A 00003505 RotateRight 06000DA9 -
Int16 06001356 IL_0058 0A003777 00003406 RotateLeft 060015F2 -
Int16 06001356 IL_0062 0A003778 00003506 RotateRight 060015F3 -
Int64 0600135E IL_0068 0A0037BB 0000340A RotateLeft 06001716 06002D07
Int64 0600135E IL_0072 0A0037BC 0000350A RotateRight 06001717 06002D0A
SByte 06001352 IL_0055 0A003755 00003404 RotateLeft 06001D26 -
SByte 06001352 IL_005F 0A003756 00003504 RotateRight 06001D27 -
UInt16 06001358 IL_0051 0A00378B 00003407 RotateLeft 06002779 -
UInt16 06001358 IL_005B 0A00378C 00003507 RotateRight 0600277A -
UInt32 0600135C IL_0050 0A0037AD 00003409 RotateLeft 0600280A 06002D06
UInt32 0600135C IL_005A 0A0037AE 00003509 RotateRight 0600280B 06002D09
UInt64 06001360 IL_005E 0A0037CF 0000340B RotateLeft 0600289B 06002D07
UInt64 06001360 IL_0068 0A0037D0 0000350B RotateRight 0600289C 06002D0A"""

CONTROLS = """Math21Cases::Bits64 0600107F IL_003F 0A002D83 100E5 0000340B
Math21Cases::Bits64 0600107F IL_0051 0A002D84 100E5 0000350B
Math21Cases::NativeBits 06001080 IL_004F 0A002D8C 100E5 00003419
Math21Cases::NativeBits 06001080 IL_0055 0A002D8D 100E5 00003519
Numeric23Cases::BitsInt32 0600135A IL_0056 0A003799 10003 0000000A
Numeric23Cases::BitsInt32 0600135A IL_0060 0A00379A 10003 0000000B
BigInteger32Cases::Shifts 0600020F IL_0045 0A000593 1011B 0000003E
BigInteger32Cases::Shifts 0600020F IL_0054 0A000594 1011B 0000003F
NativeIntegerCases::SignedRotate 06001299 IL_0003 0A0035D6 10057 0000002C
NativeIntegerCases::SignedRotate 06001299 IL_000B 0A0035D7 10057 0000002E
NativeIntegerCases::UnsignedRotate 0600129A IL_0003 0A0035D8 10057 0000002F
NativeIntegerCases::UnsignedRotate 0600129A IL_000B 0A0035D9 10057 0000002D
Wide24Cases::SignedShift 06001DAE IL_0087 0A0053B8 100C7 000C0015
Wide24Cases::SignedShift 06001DAE IL_00AA 0A0053B9 100C7 000C0016
Wide24Cases::UnsignedShift 06001DB5 IL_0078 0A0053DA 100C7 00040015
Wide24Cases::UnsignedShift 06001DB5 IL_0096 0A0053DB 100C7 00040016"""


def fragment():
    left, right, frames = [], [], []
    for line in ROTATIONS.splitlines():
        scalar, caller, offset, raw, handler, method, token, child = line.split()
        entry = "Numeric23Cases::Bits" + scalar
        name = "System." + scalar + "::" + method
        call = f"{entry}\t{offset}\t28\t{raw}\t{entry}\t{caller}\n".encode()
        native = f"{entry}\t{offset}\t100E5\t{handler}\t{entry}\t{caller}\n".encode()
        actual = f"{name}\t{offset}\t20000\t{token}\t{entry}\t{caller}\n".encode()
        left.extend([call, native] * 5)
        right.extend([call, actual] * 5)
        root = (entry, signed.IMAGE, caller, offset, raw, CORE_SHA, token, name)
        children = ()
        if child != "-":
            leaf = (entry, CORE_SHA, token, "IL_0002", child, CORE_SHA, child,
                    "System.Numerics.BitOperations::" + method)
            children = (LinkedFrame(leaf, "return", ()),)
        frames.extend([LinkedFrame(root, "return", children)] * 5)
    for line in CONTROLS.splitlines():
        entry, caller, offset, raw, opcode, handler = line.split()
        call = f"{entry}\t{offset}\t28\t{raw}\t{entry}\t{caller}\n".encode()
        native = f"{entry}\t{offset}\t{opcode}\t{handler}\t{entry}\t{caller}\n".encode()
        left.extend([call, native] * 5)
        right.extend([call, native] * 5)
    return left, right, frames


def field(frame, index, value):
    return replace(frame, row=frame.row[:index] + (value,) + frame.row[index + 1:])


class RotationEvidence(unittest.TestCase):
    def test_full_pairs_and_event_order(self):
        left, right, frames = fragment()
        events = [event.row + (event.event,) for frame in frames for event in frame.events()]
        self.assertEqual(len(events), 200)
        counts = audit.compare(left, right, iter(()), audit.parse_events(events))
        self.assertEqual((len(counts), counts.total(), set(counts.values())), (30, 150, {5}))
        for bad in (events[:-1], events[1:], events[2:] + events[:2], events + events[:2]):
            self.assertRaises(ValueError, audit.compare, left, right, iter(()), audit.parse_events(bad))

    def test_call_and_dispatch_must_match(self):
        left, right, frames = fragment()
        for index, old, new in ((0, b"0A003769", b"0A00376A"), (1, b"06000DA8", b"06000DA9"),
                                (1, b"20000", b"20001"), (1, b"Byte", b"SByte"),
                                (1, b"IL_0051", b"IL_005B"), (1, b"06001354", b"06001352")):
            changed = right.copy()
            changed[index] = changed[index].replace(old, new)
            with self.subTest(old=old):
                self.assertRaises(ValueError, audit.compare, left, changed, iter(()), iter(frames))
        wrong = [left[0], left[1].replace(b"3405", b"3505"), *left[2:]]
        for before, after, current in ((wrong, right, frames), (left, left, ()), (left, right[:-1], frames),
                                       (left[2:], right[2:], frames[1:]),
                                       (left[:2] + left, right[:2] + right, frames[:1] + frames),
                                       (left + left[:1], right + right[:1], frames)):
            self.assertRaises(ValueError, audit.compare, before, after, iter(()), iter(current))

    def test_aliases_and_integer_controls_cannot_migrate(self):
        left, right, frames = fragment()
        for control in CONTROLS.splitlines():
            raw = control.split()[3].encode()
            index = next(i for i, line in enumerate(left) if raw in line)
            redirected = right.copy()
            redirected[index + 1] = right[1]
            with self.subTest(raw=raw):
                self.assertRaises(ValueError, audit.compare, left, redirected, iter(()), iter(frames))
                self.assertRaises(ValueError, audit.compare, left[:index] + left[index + 2:],
                                  right[:index] + right[index + 2:], iter(()), iter(frames))

    def test_exact_nested_methods_and_leaf_shape(self):
        left, right, frames = fragment()
        for index in (20, 25, 50, 55, 60, 65):
            root = frames[index]
            leaf, = root.children
            for bad in (root.row, replace(root, children=()), replace(root, outcome="unwind"),
                        replace(root, children=(leaf, leaf)), field(root, 1, CORE_SHA),
                        field(root, 4, "0A002D83"), field(root, 6, leaf.row[6])):
                changed = frames.copy()
                changed[index] = bad
                self.assertRaises(ValueError, audit.compare, left, right, iter(()), iter(changed))
            for bad in (leaf.row, replace(leaf, outcome="unwind"), replace(leaf, children=(leaf,)),
                        field(leaf, 1, signed.IMAGE), field(leaf, 2, "06001684"), field(leaf, 3, "IL_0003"),
                        field(leaf, 4, "06002D08"), field(leaf, 5, signed.IMAGE),
                        field(leaf, 6, "06002D0B"), field(leaf, 7, "System.UInt64::RotateRight")):
                changed = frames.copy()
                changed[index] = replace(root, children=(bad,))
                self.assertRaises(ValueError, audit.compare, left, right, iter(()), iter(changed))
        frames[0] = replace(frames[0], children=frames[20].children)
        self.assertRaises(ValueError, audit.compare, left, right, iter(()), iter(frames))

    def test_existing_managed_roots_and_wire_bytes_are_preserved(self):
        left, right, frames = fragment()
        entry = "Numeric23Cases::BitsByte"
        prior = (entry, signed.IMAGE, "06001354", "IL_002A", "0A003766", CORE_SHA, "06000DB2", "System.Byte::IsPow2")
        child = (entry, CORE_SHA, "06000DB2", "IL_0001", "06002CED", CORE_SHA,
                 "06002CED", "System.Numerics.BitOperations::IsPow2")
        old = LinkedFrame(prior, "return", (LinkedFrame(child, "return", ()),))
        line = f"System.Byte::IsPow2\tIL_002A\t20000\t06000DB2\t{entry}\t06001354\n".encode()
        left.insert(0, line)
        right.insert(0, line)
        audit.compare(left, right, iter([old]), iter([old, *frames]))
        for bad in ([*frames, old], [old, old, *frames], [replace(old, children=()), *frames]):
            self.assertRaises(ValueError, audit.compare, left, right, iter([old]), iter(bad))
        self.assertRaises(ValueError, audit.compare, left, right, iter([old, old]), iter([old, *frames]))
        wire = [("\t".join((*ev.row, ev.event)) + "\n").encode() for frame in [old, *frames] for ev in frame.events()]
        expected = sha256(b"".join(wire[:4])).hexdigest()
        self.assertEqual(len(list(audit.managed_lines(wire, expected))), 204)
        for bad in (wire[1:], wire + wire[:1], wire + [b"resume\n"], wire[:-1] + [wire[-1].rstrip()]):
            self.assertRaises(ValueError, list, audit.managed_lines(bad, expected))

    def test_nested_declarations_count_once_and_keep_native_handlers(self):
        changes = audit.changes(audit.EXPECTED)
        by_token = {row["tokens"]: row for row in changes}
        self.assertEqual(len(by_token), 18)
        self.assertEqual([sum(int(row[k]) for row in changes) for k in ("direct", "nested", "retained")],
                         [70, 30, 10])
        for token in ("06002D06", "06002D09"):
            row = by_token[token]
            self.assertEqual((row["before"], row["after"], row["nested"]), ("UNKNOWN", "ORIGINAL", "5"))
        for token, code in (("06002D07", "0000340B"), ("06002D0A", "0000350B")):
            row = by_token[token]
            self.assertEqual((row["after"], row["nested"], row["retained"]), ("NATIVE+ORIGINAL", "10", "5"))
            self.assertEqual(row["handler_ids"], "MathScalar/" + code)
            self.assertEqual(len(row["nested_sites"].split()), 2)
        table = []
        for row in changes:
            old = {key: row[key] for key in signed.DECLARATION}
            old.update(after=row["before"], handler_ids=row["prior_handler"])
            table.append(old)
        source = [dict(row) for row in table]
        source.append(dict(source[0], module="System.Data.Common", after="UNKNOWN", handler_ids=""))
        _, tasks = audit.classify(source, audit.EXPECTED)
        self.assertEqual(tasks["TOTAL"], {"ORIGINAL": 16, "NATIVE+ORIGINAL": 2, "UNKNOWN": 1})
        for key, value in (("type", "System.Int32"), ("module", "System.Data.Common"),
                           ("handler_ids", "MathScalar/00003405"), ("signature", table[0]["signature"])):
            damaged = [dict(row) for row in table]
            damaged[-1][key] = value
            self.assertRaises(ValueError, audit.classify, damaged, audit.EXPECTED)
        self.assertRaises(ValueError, audit.classify, table + [dict(table[-1])], audit.EXPECTED)
        self.assertRaises(ValueError, audit.changes, {"0A003769": 70})

    def test_compact_archive_rejects_drift(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            tasks = list(audit.rows(audit.previous.product.SIGNED_TASKS))
            totals = {"TASK-032": (432, 19, 0, 51), "TASK-034": (4053, 149, 5, 9305),
                      "TOTAL": (19892, 183, 6, 34521)}
            for row in tasks:
                if row["task"] in totals:
                    fields = ("NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN")
                    row.update(zip(fields, totals[row["task"]], strict=True))
            audit.ledger.write(folder / "by-task.csv", list(tasks[0]), tasks)
            changes = audit.changes(audit.EXPECTED)
            audit.ledger.write(folder / "changes.csv", list(changes[0]), changes)
            manifest = "".join(f"{sha}  {name}\n" for name, sha in audit.OUTPUTS.items())
            (folder / "outputs.sha256").write_text(manifest, encoding="utf8")
            audit.verify(folder)
            for name, old, new in (("by-task.csv", b"19892", b"19893"),
                                   ("changes.csv", b"06002D09", b"06002D0A"),
                                   ("changes.csv", b"0A002D83", b"0A0037CF"),
                                   ("changes.csv", b"NATIVE+ORIGINAL", b"ORIGINAL"),
                                   ("outputs.sha256", b"declarations", b"other")):
                path = folder / name
                original = path.read_bytes()
                path.write_bytes(original.replace(old, new))
                self.assertRaises(ValueError, audit.verify, folder)
                path.write_bytes(original)
            index = folder / "declarations.csv"
            index.write_bytes(b"truncated")
            self.assertRaises(ValueError, audit.verify, folder)
            self.assertRaises(ValueError, audit.project, index, audit.EXPECTED, folder)


if __name__ == "__main__":
    unittest.main()
