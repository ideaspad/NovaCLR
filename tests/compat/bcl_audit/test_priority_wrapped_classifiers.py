"""Failure cases for the complete fixed predicate transition and its source history."""
from collections import Counter
from copy import deepcopy
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from priority_predicate_matrix import Matrix
from priority_replay import CORE_SHA, signed
from priority_wrapped_classifiers import (
    ADDED, HELPER_CLASSES, OUTPUTS, PRIOR_CALLS, Classifiers, Stream,
)
from test_priority_wrapped_predicates import repeat


class ClassifierTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.batch = Classifiers()

    def table(self):
        table = deepcopy(list(self.batch.declarations.values()))
        for token, (owner, name, state, handler) in HELPER_CLASSES.items():
            table.append(dict(signed.DECLARATION, type=owner, name=name, tokens=token, task="TASK-034",
                              before=state, after=state, handler_ids=handler))
        return table

    def test_counts_and_helper_history(self):
        streams = repeat(self.batch)
        visits = self.batch.compare(*streams)
        selected = {row["tokens"] for row in self.table()}
        stream = Stream(streams[-1], True, selected)
        for _ in stream:
            pass
        stream.finish(sha256(b"".join(streams[-1])).hexdigest(), 197)
        self.assertEqual(stream.actions, ADDED)
        actual = PRIOR_CALLS + stream.calls
        self.batch.check_calls(visits, PRIOR_CALLS, actual)
        for token, n in {"06001482": 24, "06001484": 14, "0600147E": 5, "06000D53": 5,
                         "06002778": 6, "06002CFD": 31}.items():
            self.assertEqual(actual[token, "enter"], n)
        self.assertEqual(actual["06007841", "service"], 31)
        self.assertNotIn(("06007841", "enter"), actual)
        for key in actual:
            wrong = actual.copy()
            wrong[key] -= 1
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.batch.check_calls(visits, PRIOR_CALLS, wrong)
        with self.assertRaises(ValueError):
            self.batch.check_calls(visits, Counter(), actual)

    def test_previous_originals_and_service_do_not_become_new_methods(self):
        table = self.table()
        changes, tasks = self.batch.classify(table, self.batch.expected)
        self.assertEqual(len(changes), 13)
        self.assertEqual(tasks["TOTAL"], {"NATIVE": 18, "NATIVE+ORIGINAL": 2, "ORIGINAL": 13})
        self.assertTrue(set(HELPER_CLASSES).isdisjoint(d["tokens"] for d in changes))
        self.assertEqual({d["tokens"] for d in changes if d["before"] == "NATIVE+ORIGINAL"},
                         {"06001482", "06001484"})
        self.assertEqual({d["tokens"] for d in changes if d["after"] == "NATIVE+ORIGINAL"},
                         {"0600147E", "06000D53"})

    def test_changed_or_duplicated_helper(self):
        for token in HELPER_CLASSES:
            for key in ("type", "tokens", "name", "after", "handler_ids", "missing", "duplicate"):
                table = self.table()
                row = next(r for r in table if r["tokens"] == token)
                if key == "duplicate":
                    table.append(row.copy())
                elif key == "missing":
                    table.remove(row)
                else:
                    row[key] = "incorrect"
                with self.subTest(token=token, key=key), self.assertRaises(ValueError):
                    self.batch.classify(table, self.batch.expected)

    def test_optional_assembly_is_not_the_fixed_capture(self):
        with self.assertRaises(ValueError):
            self.batch.compare(*repeat(Matrix(True)))

    def test_physical_stream_legacy_width_hash_count_and_suffix(self):
        row = b"entry\tcaller\ttoken\tIL_0000\traw\t" + CORE_SHA.encode() + b"\t06001482\tSystem.Half::IsNaN"
        sample = [row + b"\n", row + b"\tenter\n"]
        digest = sha256(b"".join(sample)).hexdigest()
        stream = Stream(sample, True, {"06001482"})
        self.assertEqual(list(stream), sample)
        stream.finish(digest, 2)
        self.assertEqual(stream.actions, {"legacy": 1, "enter": 1})
        self.assertEqual(stream.calls, {("06001482", "enter"): 1})
        for items, count, checksum in ((sample, 1, digest), (sample, 2, "f" * 64),
                                       (sample + sample[:1], 2, digest), (sample[::-1], 2, digest)):
            stream = Stream(items, True)
            next(stream)
            next(stream)
            with self.assertRaises(ValueError):
                stream.finish(checksum, count)
        with self.assertRaises(ValueError):
            next(Stream([row + b"\tenter\tjunk\n"], True))

    def test_missing_and_reordered_prior_rows(self):
        left, right, _, events = repeat(self.batch)
        site = next(s for s in self.batch.sites if s.key == "Half.IsPow2")
        prior = list(self.batch.events(site, 1))
        route = [site.dispatch("20000", "060014D5", "System.Half::IsPow2")]
        self.batch.compare(route + left, route + right, prior, prior + events)
        for changed in (prior[1:], prior[::-1], prior + prior, prior[:-1] + events[:1]):
            with self.assertRaises(ValueError):
                self.batch.compare(route + left, route + right, prior, changed + events)

    def test_archive_rejects_missing_results_or_extra_entries(self):
        with TemporaryDirectory() as work:
            folder = Path(work)
            with self.assertRaises(ValueError):
                self.batch.verify(folder, OUTPUTS)
            for file in ("by-task.csv", "changes.csv", "outputs.sha256", "unexpected.tsv"):
                (folder / file).write_bytes(b"")
            with self.assertRaises(ValueError):
                self.batch.verify(folder, OUTPUTS)


if __name__ == "__main__":
    unittest.main()
