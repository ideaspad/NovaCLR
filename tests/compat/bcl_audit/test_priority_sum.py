"""Offline counterexamples for the frozen Priority Sum audit."""
from collections import Counter
import unittest

import priority_sum as audit


class PrioritySumTests(unittest.TestCase):
    def test_owners_and_overloads(self):
        rows = [r for r in audit.report.rows(audit.ARCHIVE / "evidence.csv")
                if r["source"] == "compat_priority" and r["name"] == "Sum"]
        owners = audit.declarations(rows)
        self.assertEqual(len(owners), 50)
        self.assertEqual(sum(key[1] == audit.INT_SUM[1] for key in owners), 20)
        with self.assertRaisesRegex(ValueError, "duplicate declaration"):
            audit.declarations(rows + [rows[0]])
        with self.assertRaisesRegex(ValueError, "ownership"):
            audit.declarations([dict(row, task="TASK-039") for row in rows])

    def test_site_identity(self):
        asm, owner, signature = audit.INT_SUM
        call = dict(identity=asm, type=owner, signature=signature, name="Sum", instantiation="",
                    method="06000321", caller="CallbackRoots21Cases::Pipeline",
                    site="IL_0032", token="0A0008EA", op="28")
        row = dict(call, entry=call["caller"], opcode="28", binding=audit.priority.site(call)[3])
        for field in ("token", "binding", "opcode", "caller"):
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "identity"):
                audit.correlate([call], [dict(row, **{field: "other"})], {audit.INT_SUM: "TASK-040"})

    def test_reject_missing_or_crossed_dispatch(self):
        site = "A\tIL_0001\t28\t0A000011\tE\t06000001"
        native = "A\tIL_0001\t10001\t00000006\tE\t06000001"
        sites = {tuple(site.split("\t")): audit.INT_SUM}
        names = ["None", "LinqArray"]
        result = audit.count_dispatch(iter([site, native]), sites, names)
        self.assertEqual(result, Counter({(next(iter(sites)), "LinqArray/00000006"): 1}))
        for line in ("", native.replace("0001", "0002"), native.replace("10001", "20000"),
                     native.replace("E", "Other")):
            with self.subTest(line=line), self.assertRaises(ValueError):
                audit.count_dispatch(iter([site, line]), sites, names)


if __name__ == "__main__":
    unittest.main()
