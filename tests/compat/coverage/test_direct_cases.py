"""Offline controls for the incremental direct-case collector."""
from pathlib import Path
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import direct_cases as dc
import priority


class CandidateTests(unittest.TestCase):
    def setUp(self):
        entry = "ExampleCases::Pick"
        self.entry = entry
        self.call = {"caller": entry, "method": "06000001", "token": "0A000001", "site": "IL_0005",
                     "op": "28", "flags": 0, "identity": "Example, Version=1.0.0.0", "type": "Values",
                     "name": "Apply", "signature": "cc=00 arity=0 required=1 (Int32)->Int32",
                     "instantiation": ""}
        self.witness = {k: self.call[k] for k in ("caller", "method", "token", "site")}
        self.witness.update(entry=entry, opcode="28")
        self.key = (self.call["identity"], "Values", "method", "Apply", self.call["signature"])
        self.gap = dict(zip(dc.COLUMNS, ("TASK-001", "", "public", "NO_CASE_INDEX", *self.key), strict=True))
        self.index = {"public": ({self.key: ("TASK-001", "", "", ())}, {})}

    def joined(self, trace):
        branch = {**self.call, "token": "0A000002", "site": "IL_000A", "name": "Dead"}
        wrappers = [{"entry": True, "caller": self.entry, "method": "06000001"}]
        return priority.join([*wrappers, self.call, branch], trace, [self.entry])

    def test_executed_call_only(self):
        selected, stamps = self.joined([self.witness])
        self.assertEqual(selected, [self.call])
        rows = dc.candidates(selected, stamps, {self.key: self.gap}, self.index)
        self.assertEqual([r["site"] for r in rows], ["IL_0005"])
        self.assertEqual(rows[0]["caller"], "ExampleCases::Pick#06000001")

    def test_no_inferred_hit_from_name_or_signature(self):
        observed, stamps = self.joined([self.witness])
        for n in range(len(self.key)):
            key = list(self.key)
            key[n] += ".other"
            self.assertEqual(dc.candidates(observed, stamps, {tuple(key): self.gap}, self.index), [])
        with self.assertRaisesRegex(ValueError, "owner mismatch"):
            dc.candidates(observed, stamps, {self.key: {**self.gap, "scope": "protected"}}, self.index)

    def test_missing_and_forged_trace(self):
        for trace in ([], [{**self.witness, "token": "0A000002"}],
                      [{**self.witness, "method": "06000002"}],
                      [{**self.witness, "entry": "OtherCases::Other"}],
                      [{**self.witness, "opcode": "6F"}]):
            with self.assertRaises(ValueError):
                self.joined(trace)

    def test_duplicate_occurrences_must_have_identical_metadata(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "raw.tsv"
            line = "\t".join(self.witness[k] for k in priority.TRACE) + "\n"
            path.write_text(line * 5, encoding="utf-8")
            self.assertEqual(dc.trace_rows(path), [self.witness])
            path.write_text(line + line.replace("0A000001", "0A000002"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "inconsistent"):
                dc.trace_rows(path)

    def test_local_and_framework_offsets_can_coincide(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            path = folder / "raw.tsv"
            dependency = folder / "Library.dll"
            dependency.write_bytes(b"mock metadata")
            module = dc.digest(dependency)
            local = "1" * 64
            values = [self.witness[key] for key in priority.TRACE]
            # This is a collector unit test. Supply a distinct fake metadata
            # object, with the same caller token and IL offset in the library.
            foreign = ["Library::Wrap", values[1], "6F", "0A000003", *values[4:]]
            service = [*foreign[:2], "10089", "00000020", *foreign[4:]]
            rows = [[*values, local], [*foreign, module], [*service, module], [*values, local]]
            body = SimpleNamespace(code=b"\0" * 5 + b"\x6f\x03\x00\x00\x0a", full_name=foreign[0],
                                   ordinary_il=lambda: True)
            fixture = SimpleNamespace(method=lambda token: body, close=lambda: None)

            def write():
                path.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")

            def read(replay):
                with patch.object(dc, "Image", return_value=fixture):
                    return dc.image_rows(path, local, [dependency], [self.entry], replay=replay)

            write()
            self.assertEqual(read(False), ([self.witness], 2))
            self.assertEqual(read(True), ([self.witness], 2))
            rows[1][3] = "0A000004"
            write()
            with self.assertRaisesRegex(ValueError, "operand mismatch"):
                read(True)
            rows[1][3] = "0A000003"
            rows[2][-1] = "2" * 64
            write()
            with self.assertRaisesRegex(ValueError, "unregistered trace origin"):
                read(True)
            rows[2][-1] = module
            write()
            outside = folder / "framework.tsv"
            outside.write_bytes(outside.read_bytes() + b"unexpected\n")
            with self.assertRaisesRegex(ValueError, "extra framework"):
                read(True)

    def test_json_registration_keeps_the_archived_base_order(self):
        base = ("Microsoft.VisualBasic.Core.dll", "System.Runtime.dll", "System.Private.CoreLib.dll")
        json_images = ("System.Memory.dll", "System.Text.Encodings.Web.dll", "System.Text.Json.dll")
        self.assertEqual(tuple(dc.ASSEMBLIES), base)
        self.assertEqual(tuple(dc.PINNED["win-x64"]), base)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            folder = root / "shared/Microsoft.NETCore.App" / dc.PACK_VERSION
            folder.mkdir(parents=True)
            for name in (*base, *json_images):
                (folder / name).write_text(name, encoding="ascii")
            dependencies = tuple(folder / name for name in base)
            request = [(name, dc.digest(folder / name)) for name in json_images]
            for explicit in ([], request):
                images = dc.additional_images(root / "dotnet.exe", dependencies, explicit)
                self.assertEqual(tuple(p.name for p in images), base + (json_images if explicit else ()))

    def test_pinned_dependencies_are_local_and_unique(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            dotnet = root / "dotnet.exe"
            runtime = root / "shared/Microsoft.NETCore.App" / dc.PACK_VERSION
            runtime.mkdir(parents=True)
            extra = runtime / "Extra.dll"
            extra.write_bytes(b"fixture")
            pin = dc.digest(extra)
            request = [(extra.name, pin)]
            self.assertEqual(dc.additional_images(dotnet, (), request), (extra.resolve(),))
            for invalid in (request * 2, [("Path/Extra.dll", pin)], [("Extra.dll", "0" * 64)]):
                with self.assertRaises(ValueError):
                    dc.additional_images(dotnet, (), invalid)

    def test_fixture_cache_matches_file_name_and_source_digest(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "references.rsp").write_bytes(b"net10.0")
            compiler = [None, root / "csc.dll"]
            compiler[1].write_bytes(b"compiler")
            source = root / "case-0000/priority/One.cs"
            source.parent.mkdir(parents=True)
            source.write_text("class One {}", encoding="ascii")
            dll = source.with_name("Priority.dll")
            dll.write_bytes(b"fixture")
            summary = {"sdk": dc.SDK, "runtime": dc.PACK_VERSION,
                       "inputs_sha256": {"compiler": dc.digest(compiler[1])},
                       "files_sha256": dc.file_hashes(root),
                       "cases": [{"source": str(source), "source_sha256": dc.digest(source),
                                  "folder": "case-0000"}]}
            dc.save_json(root / "summary.json", summary)
            pin = dc.digest(root / "summary.json")
            cache = dc.cached_fixtures([(root, pin)], root, compiler)
            self.assertEqual(cache[(source.name, dc.digest(source))], (dll, dc.digest(dll), pin))
            source.write_text("class One { int x; }", encoding="ascii")
            self.assertNotIn((source.name, dc.digest(source)), cache)
            with self.assertRaisesRegex(ValueError, "prior summary pin"):
                dc.cached_fixtures([(root, "0" * 64)], root, compiler)
            compiler[1].write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "prior compiler inputs"):
                dc.cached_fixtures([(root, pin)], root, compiler)

    def test_repeated_group_paths_and_independent_pins(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for series in ("first", "second"):
                (root / series).mkdir()
                (root / series / "Same.cs").write_text("", encoding="ascii")
            self.assertEqual(len(dc.source_files([root / "first", root / "second"])), 2)
            with self.assertRaisesRegex(ValueError, "duplicate"):
                dc.source_files([root / "first", root / "first/Same.cs"])
            path = root / "members.csv"
            dc.write_csv(path, dc.COLUMNS, [self.gap.values()])
            pin = dc.digest(path)
            self.assertEqual(dc.missing(path, pin), {self.key: self.gap})
            path.write_bytes(path.read_bytes().replace(b"Apply", b"Other"))
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                dc.missing(path, pin)


if __name__ == "__main__":
    unittest.main()
