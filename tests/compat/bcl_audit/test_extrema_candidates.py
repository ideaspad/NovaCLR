"""Negative controls for the frozen batch-sixteen extrema inventory."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
import extrema_candidates as audit


class ExtremaInventory(unittest.TestCase):
    def test_observed_native_pair(self):
        row = b"Numeric23Cases::SingleInterpolation\tIL_006A\t28\t0A0037EF\tNumeric23Cases::SingleInterpolation\t06001366\n"
        next_row = row.replace(b"28\t0A0037EF", b"100E5\t00005C0C")
        key = tuple(row.decode().strip().split("\t"))
        calls = {key: {"handler_ids": "MathScalar/00005C0C"}}
        self.assertEqual(audit.visits(iter([row, next_row] * 5), calls), {key: 5})
        for bad in ([row], [row, next_row] * 6, [row, next_row.replace(b"5C0C", b"5C0D")],
                    [row, next_row.replace(b"100E5", b"20000")], [row, next_row.replace(b"1366", b"1369")],
                    [row.replace(b"37EF", b"37F0"), next_row] * 5):
            self.assertRaises(ValueError, audit.visits, iter(bad), calls)

    def test_static_edges_are_not_observations(self):
        signature = "cc=00 arity=0 required=2 (Double,Double)->Double"
        lines = [
            '["module","System.Private.CoreLib","test"]',
            '["method","System.Double","IsNaN","shape","0600120D","IL","",true,8,true]',
            '["method","System.Double","MaxNumber","' + signature + '","0600128C","IL","",true,34,true]',
            '["edge",5,"call","0600120D","","0600120D"]',
            '["module","Other","other"]',
            '["method","Other","Fake","shape","0600128C","IL","",false,1,true]',
        ]
        methods, edges = audit.graph(lines)
        row = dict(type="System.Double", name="MaxNumber", tokens="0600128C", signature=signature)
        self.assertEqual(audit.describe(row, {}, methods, edges),
                         (34, 1, "IL_0005/0600120D->0600120D/System.Double::IsNaN/NOT_INDEXED"))
        self.assertRaises(ValueError, audit.describe, dict(row, type="System.Single"), {}, methods, edges)
        edges["0600128C"][0][1] = "callvirt"
        self.assertRaises(ValueError, audit.describe, row, {}, methods, edges)


if __name__ == "__main__":
    unittest.main()
