"""Offline controls for the closed byref constructor replay."""
from collections import Counter
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from priority_replay import CORE_SHA, TABLES, digest, ledger, physical, signed
from priority_span_elements import Constructors, DEFS, OUTPUTS, RO, RW, declaration


def sample(batch):
    old, new, managed = [], [], []
    for call, site in batch.calls.items():
        before, after = batch.routes(site)
        for visit in range(batch.expected[site]):
            old.extend((call, before))
            new.extend((call, after))
            managed.extend(batch.events(site, visit))
    return old, new, [], managed


def table():
    return [declaration(owner) for owner in DEFS]


class ElementConstructors(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.batch = Constructors()
        cls.streams = sample(cls.batch)

    def copy(self):
        return [list(stream) for stream in self.streams]

    def test_both_constructors_and_unsafe_service(self):
        counts = self.batch.compare(*self.streams)
        self.assertEqual((len(counts), counts.total(), len(self.streams[3])), (12, 60, 150))
        self.assertEqual(Counter(e.split(b"\t")[6] for e in self.streams[3]),
                         {b"06001E77": 60, b"06001CD7": 60, b"06008380": 30})
        changes, totals = self.batch.classify(table(), counts)
        self.assertEqual(totals["TASK-031"], {"ORIGINAL": 2})
        self.assertEqual([row["type"] for row in changes], [RO, RW])
        self.assertEqual([row["unsafe_as_ref"] for row in changes], ["30", "0"])
        for row in changes:
            self.assertEqual(row["prior_handler"], "SpanOperation/00000047")
            self.assertEqual((row["direct"], row["returns"], row["physical_sites"]), ("30", "30", "5"))
            self.assertEqual(len(row["sites"].split()), 5)
            self.assertEqual(len(row["entries"].split()), 6)
            self.assertEqual(row["sites"].count("/10"), 1)
        self.assertEqual(self.batch.changes(dict(reversed(list(counts.items())))), changes)

    def test_original_route_and_target(self):
        for side, old, new in ((0, b"00000047", b"00000048"), (0, b"1005F", b"10087"),
                               (1, b"06001E77", b"06001E78"), (1, b"06001CD7", b"06001CD8"),
                               (1, b"20000", b"20001"), (1, b"\t73\t", b"\t28\t"),
                               (1, b"0A0042AB", b"0A0042AC")):
            with self.subTest(old=old, new=new):
                streams = self.copy()
                position = next(i for i, row in enumerate(streams[side]) if old in row)
                streams[side][position] = streams[side][position].replace(old, new)
                with self.assertRaises(ValueError):
                    self.batch.compare(*streams)

    def test_shared_helper_callers(self):
        streams = self.copy()
        for side in streams[:2]:
            for index, line in enumerate(side):
                side[index] = line.replace(b"::LocalElement", b"::ManagedElement")
        with self.assertRaises(ValueError):
            self.batch.compare(*streams)

    def test_wrong_unsafe_identity_or_event(self):
        for marker, replacement in ((b"2B0004B5", b"2B0004B3"), (b"06008380", b"0600837F"),
                                    (b"service", b"enter"), (b"IL_0002", b"IL_0003"),
                                    (b"06001CD7", b"06001E77"), (b"::AsRef", b"::Add"),
                                    (CORE_SHA.encode(), signed.IMAGE.encode())):
            with self.subTest(marker=marker):
                streams = self.copy()
                index = next(i for i, line in enumerate(streams[3]) if b"::AsRef" in line)
                old = streams[3][index]
                streams[3][index] = old.replace(marker, replacement)
                self.assertNotEqual(old, streams[3][index])
                with self.assertRaisesRegex(ValueError, "tree"):
                    self.batch.compare(*streams)

    def test_event_and_dispatch_counts(self):
        for index in (0, 1, 3):
            for increase in (True, False):
                with self.subTest(index=index, increase=increase):
                    streams = self.copy()
                    if increase:
                        streams[index].append(streams[index][-1])
                    else:
                        streams[index].pop()
                    with self.assertRaises(ValueError):
                        self.batch.compare(*streams)

    def test_preserve_other_root(self):
        site = next(iter(self.batch.sites))
        prior = [site.entry, signed.IMAGE, site.caller, "IL_0029", "0A000620", CORE_SHA,
                 "06001E7A", RW + "::get_Length"]
        root = [physical(prior + [event]) for event in ("enter", "return")]
        streams = self.copy()
        for side in streams[:2]:
            side[:0] = [site.dispatch("28", "0A000620"), site.dispatch("20000", "06001E7A", prior[7])]
        streams[2].extend(root)
        streams[3][:0] = root
        self.batch.compare(*streams)
        streams[3][0] = streams[3][0].replace(b"IL_0029", b"IL_002A")
        with self.assertRaisesRegex(ValueError, "previous managed"):
            self.batch.compare(*streams)

    def test_signature_and_census(self):
        for field, value in (("after", "ORIGINAL"), ("handler_ids", "SpanOperation/00000048"),
                             ("signature", "cc=20 arity=0 required=1 (!0[])->Void"),
                             ("type", RO), ("kind", "method"), ("module", "System.Runtime")):
            records = table()
            records[0][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                self.batch.classify(records, self.batch.expected)
        for records in (table()[:1], table() + table()):
            with self.assertRaises(ValueError):
                self.batch.classify(records, self.batch.expected)

    def test_compact_table_integrity(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            records = table()
            ledger.write(folder / "prior.csv", list(records[0]), records)
            self.batch.project(folder / "prior.csv", self.batch.expected, folder)
            outputs = {file: digest(folder / file) for file in TABLES}
            self.assertEqual(outputs["changes.csv"], OUTPUTS["changes.csv"])
            self.batch.verify(folder, outputs)
            (folder / "outputs.sha256").write_bytes(b"")
            with self.assertRaisesRegex(ValueError, "manifest"):
                self.batch.verify(folder, outputs)
