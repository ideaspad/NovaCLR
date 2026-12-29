"""Mutation checks for ordered generic helper visits."""
import unittest

from generic_contexts import observe


class Pairing(unittest.TestCase):
    def setUp(self):
        self.parent = "Entry", "06000001", "IL_0001", "2B000002"
        self.child = "06000003", "IL_0006", "2B000004"
        self.group = [
            "Entry\tIL_0001\t28\t2B000002\tEntry\t06000001",
            "Helper\tIL_0006\t28\t2B000004\tEntry\t06000003",
            "Helper\tIL_0000\t10119\t0D0008A8\tEntry\t06000003",
        ]

    def match(self, events):
        return observe(events, {self.parent: self.child[0]}, {self.child: dict(caller="Helper", opcode="call")},
                       {(self.parent, self.child): None})

    def test_ordered_calls(self):
        matches = self.match(self.group * 5)
        lines = [(i, i+1, i+2) for i in range(1, 16, 3)]
        self.assertEqual(matches[self.parent, self.child], (("10119", "0D0008A8"), lines))

    def test_mutations(self):
        for index, before, after in [
            (0, "2B000002", "2B000009"), (0, "06000001", "06000007"), (0, "28", "6F"),
            (1, "Helper", "Other"), (1, "28", "6F"), (1, "Entry", "Other"),
            (2, "10119", "20000"), (2, "0D0008A8", "0C0008A8"), (2, "06000003", "06000004"),
            (2, "IL_0000", "IL_0003"), (2, "Entry", "Other"),
        ]:
            events = self.group * 5
            events[index] = events[index].replace(before, after)
            with self.subTest(index=index, before=before), self.assertRaises(ValueError):
                self.match(events)

    def test_partial_trace(self):
        for data in ([], (self.group * 5)[:-1], self.group[1:] + self.group * 5,
                     self.group * 5 + self.group[2:], self.group[:1] * 5):
            with self.assertRaises(ValueError):
                self.match(data)


if __name__ == "__main__":
    unittest.main()
