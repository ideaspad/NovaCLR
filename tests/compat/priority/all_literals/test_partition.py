"""The task split must preserve every direct-call gap, including constants."""
import unittest

from partition import classify, declaration


class PartitionTests(unittest.TestCase):
    def setUp(self):
        self.item = ["A, Version=10.0.0.0", "Owner", "Mode", "Int32", "Foreign", "32854", "01000000"]
        self.row = dict(assembly_identity=self.item[0], type="Owner", name="Mode",
                        signature="valuetype [A]Foreign", kind="field", scope="public")
        self.entries = {("A", "Owner", "Mode"): "F00000"}

    def test_counts_and_references(self):
        other = dict(self.row, kind="property")
        selected, remaining = classify([other, self.row], [self.item], self.entries)
        self.assertEqual(remaining, [other])
        self.assertEqual(selected, [dict(self.row, inline="F00000", reflection="Fields000::F000")])

    def test_binding(self):
        for field in self.row:
            with self.subTest(field=field), self.assertRaises(ValueError):
                classify([dict(self.row, **{field: self.row[field] + "X"})], [self.item], self.entries)

    def test_duplicates(self):
        for rows, inventory in (([self.row] * 2, [self.item]), ([self.row], [self.item] * 2)):
            with self.assertRaises(ValueError):
                classify(rows, inventory, self.entries)

    def test_primitive(self):
        self.assertEqual(declaration([*self.item[:3], "NullReference", "", "32854", "00000000"])[3], "String")
        self.assertEqual(declaration([*self.item[:3], "Byte", "", "32854", "01"])[3], "Byte")


if __name__ == "__main__":
    unittest.main()
