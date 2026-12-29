"""Structural checks for an ldsfld that invokes an implicit type initializer."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import parse_events


APP, LIB = "a" * 64, "b" * 64
ROOT = ("Caller::Run", APP, "06000001", "IL_000C", "0A000004", LIB, "06000002", "Owner::get_Value")
FIELD = (ROOT[0], LIB, ROOT[6], "IL_0000", "04000001", LIB, "06000003", "Owner::.cctor")


def wrap(*children, outcome="return"):
    return (ROOT + ("enter",), *children, ROOT + (outcome,))


class FieldInitializerTests(unittest.TestCase):
    def test_normal_and_fault(self):
        enter = FIELD + ("enter",)
        fault = (FIELD[0], LIB, FIELD[6], "IL_0023", "00000000", LIB, FIELD[6], FIELD[7], "throw")
        success = wrap(enter, FIELD + ("return",))
        failure = wrap(enter, fault, FIELD + ("unwind",), outcome="unwind")
        first, second = parse_events(success + failure)
        self.assertEqual(first.children[0].row, FIELD)
        self.assertEqual(second.children[0].outcome, "unwind")
        self.assertEqual([e.row + (e.event,) for e in second.events()], list(failure))

    def test_wrong_operand_or_owner(self):
        for index, value in ((4, "04000000"), (4, "0400000g"), (4, "0400000"), (5, APP),
                             (6, "06000000"), (7, "Owner::.ctor"), (7, "Owner::get_Value")):
            row = FIELD[:index] + (value,) + FIELD[index + 1:]
            with self.subTest(index=index, value=value), self.assertRaises(ValueError):
                list(parse_events(wrap(row + ("enter",), row + ("return",))))

    def test_wrong_context(self):
        begin, end = FIELD + ("enter",), FIELD + ("return",)
        for stream in ((FIELD,), (begin, end), wrap(begin), wrap(end), wrap(begin, FIELD + ("unwind",)),
                       wrap(FIELD + ("service",)), wrap(FIELD + ("callback",)), wrap(FIELD + ("throw",))):
            with self.subTest(stream=stream), self.assertRaises(ValueError):
                list(parse_events(stream))


if __name__ == "__main__":
    unittest.main()
