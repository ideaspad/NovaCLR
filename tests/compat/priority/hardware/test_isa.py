"""Regression checks for the task 034 direct ISA diagnostic."""
from pathlib import Path
import tempfile
import unittest

import isa


class Arguments(unittest.TestCase):
    def test_nested_types(self):
        self.assertEqual(isa.arguments("cc=00 arity=0 required=2 (valuetype [System.Runtime]"
                                       "System.ValueTuple" + chr(96) + "2<Int32,UInt64>,Byte)->Void"),
                         "default(System.ValueTuple<Int32,UInt64>), default(Byte)")
        self.assertEqual(isa.arguments("cc=00 arity=0 required=0 ()->Void"), "")

    def test_bad_shape(self):
        for bad in ("required=1 ()", "required=0 (Byte)", "required=1 (T<Int32)",
                    "required=1 (Byte*)", "required=1 (X;Y)", "required=1 (T>Int32<)"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                isa.arguments("cc=00 arity=0 " + bad + "->Void")

    def test_ledger_digest(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "members.csv"
            path.write_bytes(b"invalid\n")
            with self.assertRaisesRegex(ValueError, "members.csv"):
                list(isa.select(path))


class Diagnose(unittest.TestCase):
    line = b"  invoke: 0x060000A0 IL_0001: unbound external method [Isa.dll!IsaCases.M0010]\r\n"

    def replay(self, data):
        row = {"probe": "M0010", "method_token": "060000A0",
               "plain": "unmatched", "traced": "unmatched"}
        with tempfile.TemporaryDirectory() as folder:
            for name in ("plain", "traced"):
                (Path(folder) / (name + ".err")).write_bytes(data)
            isa.diagnose(Path(folder), [row])
        return row

    def test_complete(self):
        row = self.replay(self.line * 5)
        self.assertEqual(row["plain_stage"], "binding")
        self.assertEqual(row["traced_il"], "IL_0001")

    def test_partial_or_mixed(self):
        for suffix in (b"", self.line * 2, self.line.replace(b"IL_0001", b"IL_0002")):
            row = self.replay(self.line * 4 + suffix)
            self.assertEqual(row["plain_stage"], "inspect")
            self.assertEqual(row["traced_il"], "")

    def test_wrong_method(self):
        with self.assertRaisesRegex(ValueError, "M0010"):
            self.replay(self.line.replace(b"A0", b"B0") * 5)


if __name__ == "__main__":
    unittest.main()
