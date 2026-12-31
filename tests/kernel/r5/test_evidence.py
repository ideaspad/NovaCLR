"""Negative controls for evidence handling. No VM result comes from these synthetic rows."""

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from observe import compare, expected
from pair import linked


class Controls(unittest.TestCase):
    def test_nonzero_or_extra_row(self):
        good = b"method,input,result\r\nExample,-5,2\r\n"
        self.assertTrue(compare(0, good, "Example", "-5", "2"))
        for code, output in ((1, good), (None, good), (0, good + b"Example,-5,2\n"),
                             (0, good.replace(b"Example", b"Other")), (0, good.replace(b"-5", b"5"))):
            self.assertFalse(compare(code, output, "Example", "-5", "2"))

    def test_duplicate_reference_key(self):
        rows = [f"{m},{x},1" for m in ("CopyReference", "CopyData", "Grow") for x in (37, -5)]

        def body(lines):
            return ("method,input,result\n" + "\n".join(lines)).encode()

        self.assertEqual(len(expected("all", body(rows))), 6)
        for invalid in (rows[:-1], rows[:-1] + [rows[0]], rows + [rows[0]]):
            with self.assertRaises(ValueError):
                expected("all", body(invalid))

    def test_cross_configuration_link(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp) / "assignment-Release"
            folder.mkdir()
            lib = Path(temp) / "sdk-Release/lib/novaclr.lib"
            old = Path(temp) / "sdk-Debug/lib/novaclr.lib"
            for flag, selected in (("/MD", lib), ("/MDd", lib), ("/MD", old)):
                command = dict(Name="consumer", Arguments=[flag, "/link", str(selected)], ExitCode=0, TimedOut=False)
                (folder / "commands.jsonl").write_text(json.dumps(command), encoding="utf-8")
                if flag == "/MD" and selected == lib:
                    linked(folder, "Release", lib)
                else:
                    with self.assertRaises(ValueError):
                        linked(folder, "Release", lib)


if __name__ == "__main__":
    unittest.main()
