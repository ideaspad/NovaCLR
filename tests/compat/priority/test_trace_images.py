"""Offline checks of the Priority trace projections. Run with Python -B."""
from pathlib import Path
import tempfile
import unittest

from verify import traces


APP = "a" * 64
FRAMEWORK = "b" * 64
ENTRY = "SampleCases::Read"


def record(image, op="28", token="0A000001", entry=ENTRY):
    # Intentionally collide across images, even in the caller display name.
    return f"{ENTRY}\tIL_0005\t{op}\t{token}\t{entry}\t06000001\t{image}"


class TraceImages(unittest.TestCase):
    def project(self, rows):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        folder = Path(temporary.name)
        (folder / "raw-images.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")
        traces(folder, {ENTRY}, APP, {FRAMEWORK})
        return {file.name: file.read_text(encoding="utf-8").splitlines() for file in folder.glob("*.tsv")}

    def test_ownership_service_and_multiplicity(self):
        app = record(APP)
        method = record(FRAMEWORK, "6F", "06000015")
        service = record(FRAMEWORK, "10089", "00000020")
        raw = [app, method, service] * 2
        result = self.project(raw)
        self.assertEqual(result["raw-images.tsv"], raw)
        self.assertEqual(result["raw.tsv"], [row.rsplit("\t", 1)[0] for row in raw])
        self.assertEqual(result["trace.tsv"][1:], [app.rsplit("\t", 1)[0]])
        self.assertEqual(result["framework.tsv"][1:], [method])
        self.assertEqual(result["services.tsv"][1:], [service])

    def test_reject_origin_and_conflicts(self):
        for change in (record("c" * 64), record(APP.upper()), record(APP, entry="Other::Entry"),
                       record(APP, "6F"), record(APP, token="0A000007"), record(APP, "20000"),
                       record(FRAMEWORK, token="06000008"), record(FRAMEWORK, "1011F", "00000009")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.project([record(APP), record(FRAMEWORK), record(FRAMEWORK, "1011F", "00000007"), change])

    def test_missing_application_trace(self):
        with self.assertRaisesRegex(ValueError, "missing application trace"):
            self.project([record(FRAMEWORK), record(FRAMEWORK, "1011F", "00000007")])


if __name__ == "__main__":
    unittest.main()
