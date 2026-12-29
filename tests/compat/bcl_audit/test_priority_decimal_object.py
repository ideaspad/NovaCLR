"""Negative controls for Priority batch 37. No live captures are read here."""
from pathlib import Path
import tempfile
import unittest

from priority_decimal_object import CORE_SHA, INPUTS, OUTPUTS, SITES, migration, signed
from priority_replay import digest, ledger, physical


def fixture():
    old, new, prior, current = [], [], [], []
    site = SITES[0]
    keep = physical(("System.String::get_Length", "IL_0001", "20000", "060009E2", site.entry, site.caller))
    frame = (site.entry, signed.IMAGE, site.caller, "IL_0001", "0A000026",
             CORE_SHA, "060009E2", "System.String::get_Length")
    for visit in range(len(INPUTS)):
        old.append(keep)
        new.append(keep)
        for kind in ("enter", "return"):
            prior.append(physical((*frame, kind)))
            current.append(prior[-1])
        for site in SITES:
            native, original = migration.routes(site)
            call = site.dispatch("28", site.raw)
            old.extend((call, native))
            new.extend((call, original))
            current.extend(migration.events(site, visit))
    return old, new, prior, current


class DecimalReceiverReplay(unittest.TestCase):
    def test_paths(self):
        streams = fixture()
        counts = migration.compare(*streams)
        self.assertEqual((len(counts), counts.total()), (9, 45))
        self.assertEqual(len(streams[3]) - len(streams[2]), 215)
        fields = ("direct", "returns", "unwinds", "comparisons", "resource_getters", "services", "events")
        self.assertEqual({r["name"]: tuple(int(r[f]) for f in fields) for r in migration.changes(counts)},
                         {"Scale": (15, 15, 0, 0, 0, 0, 30),
                          "Equals": (15, 15, 0, 5, 0, 0, 80),
                          "CompareTo": (15, 10, 5, 5, 5, 10, 105)})

    def test_physical_coverage(self):
        old, new, prior, current = fixture()
        for changed in ((old[:-2], new[:-2], prior, current),
                        (old + old[-2:], new + new[-2:], prior, current),
                        (old, new, prior, current + current[-1:])):
            with self.assertRaises(ValueError):
                migration.compare(*changed)

    def test_exact_native_and_original_routes(self):
        for stream, pattern, change in ((0, b"00000008", b"00000009"), (0, b"0000003D", b"0000003C"),
                                        (1, b"::get_Scale", b"::Scale"), (1, b"060003A1", b"060003A2"),
                                        (1, b"20001", b"20000"), (1, b"0600039E", b"0600039F")):
            self.change(stream, pattern, change)

    def test_bad_exception_path(self):
        for pattern, change in ((b"06001FDE", b"06001FDF"), (b"06001F56", b"06001F57"),
                                (b"06000C87", b"06000C88"), (b"IL_0017", b"IL_0018"),
                                (b"\tthrow\n", b"\treturn\n"), (b"\tunwind\n", b"\treturn\n")):
            self.change(3, pattern, change)

    def test_nested_comparison_and_prior(self):
        for pattern in (b"06000473", b"0600044B", b"0600044E", b"060009E2", b"0A001618", b"IL_004D"):
            self.change(3, pattern, b"00000000")

    def change(self, stream, pattern, change):
        streams = fixture()
        data = streams[stream]
        i = next(i for i, row in enumerate(data) if pattern in row)
        data[i] = data[i].replace(pattern, change, 1)
        with self.assertRaises(ValueError):
            migration.compare(*streams)

    def test_property_identity_and_duplicate(self):
        index = list(migration.declarations.values())
        for invalid in (index + [index[0]], index[1:], [dict(index[0], name="get_Scale"), *index[1:]],
                        [dict(index[0], signature="cc=20 arity=0 required=0 ()->Byte"), *index[1:]]):
            with self.assertRaises(ValueError):
                migration.classify([dict(r) for r in invalid], migration.expected)

    def test_compact_archive(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            delta = migration.changes(migration.expected)
            ledger.write(folder / "changes.csv", list(delta[0]), delta)
            self.assertEqual(digest(folder / "changes.csv"), OUTPUTS["changes.csv"])
            (folder / "by-task.csv").write_bytes(b"unit fixture\n")
            expected = {**OUTPUTS, "by-task.csv": digest(folder / "by-task.csv")}
            manifest = "".join(f"{sha}  {name}\n" for name, sha in expected.items())
            (folder / "outputs.sha256").write_bytes(manifest.encode())
            migration.verify(folder, expected)
            (folder / "declarations.csv").write_bytes(b"changed\n")
            with self.assertRaises(ValueError):
                migration.verify(folder, expected)


if __name__ == "__main__":
    unittest.main()
