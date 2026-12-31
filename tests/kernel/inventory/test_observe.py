"""Replay and perturb actual local observations. Never submit these controls as evidence."""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import observe  # noqa: E402


def read(path):
    return json.loads(path.read_bytes())


def load(root, run):
    folder = root / run.split(".")[0]
    return [(folder / (run + ".audit." + suffix)).read_text(encoding="utf8") for suffix in ("stdout", "stderr")]


class TraceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not hasattr(cls, "root"):
            raise unittest.SkipTest("provide observe.py --out directory with --capture")
        selected = sorted((cls.root / "KernelCases").glob("*.audit.stdout"))
        run = "KernelCases.Interior.37" if len(selected) > 1 else selected[0].name.removesuffix(".audit.stdout")
        cls.stream, cls.ledger = load(cls.root, run)

    def test_raw_and_declaration_union(self):
        seen, keys, ids = set(), set(), set()
        for file in self.root.glob("*/hits.json"):
            for hit in read(file):
                self.assertNotIn(hit["event_id"], ids)
                ids.add(hit["event_id"])
                blob = file.parent / "blobs" / hit["raw"]
                self.assertEqual(hashlib.sha256(blob.read_bytes()).hexdigest(), hit["raw"])
                data = read(blob)
                trace, metrics = observe.parse_trace(*load(self.root, hit["run"]))
                self.assertEqual(data["trace"], trace)
                self.assertEqual(data["outcome"]["result"], metrics["result"])
                self.assertEqual(trace[hit["step"] - 1]["backend"], hit["backend"])
                if hit["case_id"]:
                    keys.add(hit["case_id"])
                    seen.add((hit["run"], hit["case_id"]))
        with (self.root / "declarations.csv").open(encoding="utf8") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 54602)
        self.assertEqual(len({r["case_id"] for r in rows}), 54602)
        self.assertEqual(keys, {r["case_id"] for r in rows if r["state"] == "REVIEW_REQUIRED"})
        self.assertGreaterEqual(len(seen), len(keys))
        self.assertEqual(read(self.root / "summary.json")["not_run"], 54602 - len(keys))

    def test_truncation_and_duplicate(self):
        lines = self.stream.splitlines(keepends=True)
        with self.assertRaisesRegex(ValueError, "truncated"):
            observe.parse_trace("".join(lines[:-1]), self.ledger)
        with self.assertRaisesRegex(ValueError, "non-contiguous"):
            observe.parse_trace(lines[0] + lines[1] + "".join(lines[1:]), self.ledger)

    def test_backend(self):
        for name, altered in (("interp", "aot"), ("aot", "interp")):
            if "," + name + "," in self.stream:
                stream = self.stream.replace("," + name + ",", "," + altered + ",", 1)
                with self.assertRaisesRegex(ValueError, "frame counter"):
                    observe.parse_trace(stream, self.ledger)

    def test_wrong_caller(self):
        trace, _ = observe.parse_trace(self.stream, self.ledger)
        i = next(i for i, row in enumerate(trace) if row["entry"] and row["image"])
        trace[i-1]["target_image"] = 0
        rows = list(observe.observations(trace))
        self.assertTrue(any(body is trace[i] and source is None for _, body, _, source in rows))
        self.assertFalse(any(body is trace[i] and source == "original_il" for _, body, _, source in rows))

    def test_loop_back_to_zero(self):
        trace, _ = observe.parse_trace(self.stream, self.ledger)
        trace[1]["pc"] = 0
        entries = Counter(category for _, _, category, _ in observe.observations(trace))
        self.assertEqual(entries["root"], 1)
        self.assertEqual(entries["body"], sum(t["entry"] for t in trace) - 1)

    def test_uncharged_collection(self):
        trace, _ = observe.parse_trace(self.stream, self.ledger)
        if not any(e["collections"] for e in trace):
            self.skipTest("requires explicit collection")
        i = next(i for i, row in enumerate(trace) if observe.NAMES[row["service"]] == "Collect")
        trace[i + 1]["collections"] = trace[i]["collections"]
        hits = [src for _, _, name, src in observe.observations(trace) if name == "Collect"]
        self.assertEqual(hits, [None])

    def test_broken_type_query(self):
        if not (self.root / "KernelCases/KernelCases.Fill.41.audit.stdout").exists():
            self.skipTest("requires the Fill capture")
        trace, _ = observe.parse_trace(*load(self.root, "KernelCases.Fill.41"))
        i = next(i for i, e in enumerate(trace) if e["cil"] == 0xD0 and e["op"] == "nop")
        trace[i]["cil"] = 0
        hits = [src for _, _, name, src in observe.observations(trace) if name.startswith("type_query_")]
        self.assertEqual(hits, [None, None])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", type=Path, required=True)
    TraceTests.root = parser.parse_args().capture
    unittest.main(argv=[sys.argv[0]], verbosity=2)
