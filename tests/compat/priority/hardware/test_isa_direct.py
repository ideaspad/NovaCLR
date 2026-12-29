"""Small independent controls for the ISA exception suite, no SDK required."""
from pathlib import Path
import tempfile
import unittest

import isa_direct as direct
import isa_negative


class DirectIsa(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.members = direct.inventory()

    def test_selection(self):
        members = self.members
        self.assertEqual(len(members), 7258)
        self.assertEqual(len({(r["type"], r["name"], r["signature"]) for r in members}), len(members))
        self.assertTrue(all(r["kind"] == "method" and r["task"] == "TASK-034" for r in members))
        self.assertTrue(all("*" not in r["signature"] and "&" not in r["signature"] for r in members))
        self.assertNotIn("CpuId", [r["name"] for r in members])
        self.assertEqual({r["type"].split(".")[3] for r in members}, {"Arm", "X86", "Wasm"})

    def test_expected_control_flow(self):
        table = [f"IsaCases\tM{i:04d}\t-1\t-2\t0\t2147483647\t-2147483648"
                 for i in range(len(self.members))]
        direct.validate_results([{} for _ in table], table)
        for first in (table[1], table[0].replace("IsaCases", "OtherCases"),
                      table[0].replace("-1", "0"), table[0] + "\t1"):
            with self.subTest(first=first), self.assertRaises(ValueError):
                direct.validate_results([{} for _ in table], [first, *table[1:]])
        with self.assertRaises(ValueError):
            direct.validate_results([], [])

    def test_full_trace_order(self):
        rows = [{"probe": f"M{i:04d}", "site": "IL_0001", "member_ref": f"0A00000{i}",
                 "method_token": f"0600000{i}"} for i in (1, 2)]
        single = [direct.site(row) + "\n" for row in rows]
        raw = [s for s in single for _ in range(5)]
        with tempfile.TemporaryDirectory() as tmp:
            run = Path(tmp)
            source = run / "raw.tsv"
            source.write_bytes("".join(raw).encode("ascii"))
            sites = direct.check_raw(run, rows)
            self.assertEqual(sites, ("\t".join(direct.TRACE) + "\n" + "".join(single)).encode("ascii"))
            for malformed in (raw[:-1], [*raw, raw[-1]], list(reversed(raw)),
                              [raw[-1], *raw[1:]], [raw[0].replace("0A", "0B"), *raw[1:]]):
                source.write_bytes("".join(malformed).encode("ascii"))
                with self.assertRaises(ValueError):
                    direct.check_raw(run, rows)

    def test_mutation_targets(self):
        for label, owner, name, old, new in isa_negative.MUTATIONS:
            with self.subTest(label=label):
                self.assertEqual(len(old), len(new))
                self.assertNotEqual(old, new)
                self.assertTrue(any(r["type"].endswith("." + owner) and r["name"] == name
                                    for r in self.members))


if __name__ == "__main__":
    unittest.main()
