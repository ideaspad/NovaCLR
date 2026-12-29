"""Offline controls for direct-case union and callvirt ownership."""

from pathlib import Path
import json
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import merge_direct_cases as merge


class DirectUnionTests(unittest.TestCase):
    def setUp(self):
        self.parent = "System.Globalization.Calendar"
        self.child = "System.Globalization.GregorianCalendar"
        self.method = "GetYear"
        signature = "cc=20 arity=0 required=1 (valuetype [System.Runtime]System.DateTime)->Int32"
        identity = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
        self.base_key = (identity, self.parent, "method", self.method, signature)
        self.override = (identity, self.child, *self.base_key[2:])
        self.gaps = {self.override: dict(zip(merge.direct.COLUMNS,
                     ("TASK-042", "", "public", "NO_CASE_INDEX", *self.override), strict=True))}
        self.index = {"public": ({k: ("TASK-042", "", "", ()) for k in (self.base_key, self.override)}, {})}
        self.call = {"op": "6F", "identity": identity, "type": self.parent, "signature": signature,
                     "name": self.method, "method": "06000002", "site": "IL_0010"}

    def classify(self, call, observed=True, passed=True):
        found = list(merge.locate([call], [call] if observed else [], self.index, self.gaps,
                                  {self.base_key}, passed))
        focus, = merge.focus_rows([self.child], self.gaps, found)
        return found[0][1], focus[-2:]

    def test_callvirt_on_base_slot_is_only_a_hint(self):
        result, detail = self.classify(self.call)
        self.assertEqual(result, "already-indexed")
        self.assertEqual(detail, ["no-direct-reference", self.parent])

    def test_exact_override_requires_its_own_declaring_reference(self):
        for opcode in ("28", "6F"):
            result, detail = self.classify({**self.call, "type": self.child, "op": opcode})
            self.assertEqual(result, "candidate")
            self.assertEqual(detail, ["candidate", ""])

    def test_dead_sites_failed_cases_and_wrong_signatures(self):
        call = {**self.call, "type": self.child}
        self.assertEqual(self.classify(call, observed=False)[0], "not-observed")
        self.assertEqual(self.classify(call, passed=False)[0], "failed-file")
        self.assertEqual(self.classify({**call, "signature": self.call["signature"] + "[] "})[0],
                         "unresolved")

    def test_reject_substituted_batch_and_extra_claims(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "summary.json").write_text("{}", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "batch pin"):
                merge.read_batch(folder, "0" * 64)
            path = folder / "candidates.csv"
            merge.write_csv(path, merge.KEY, [self.override, self.override])
            with self.assertRaisesRegex(ValueError, "reconstructed rows"):
                merge.validate_csv(path, merge.KEY, [self.override])


class ImageReplayTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name).resolve()
        self.folder = root / "capture"
        self.work = self.folder / "case-0000/priority"
        self.work.mkdir(parents=True)
        self.dotnet = root / "dotnet.exe"
        self.dotnet.write_bytes(b"local")
        self.compiler = root / "sdk" / merge.SDK / "Roslyn/bincore/csc.dll"
        self.compiler.parent.mkdir(parents=True)
        self.compiler.write_bytes(b"compiler")
        pack = root / "shared/Microsoft.NETCore.App" / merge.PACK_VERSION
        pack.mkdir(parents=True)
        self.extras = ("Zeta.dll", "Alpha.dll")
        self.names = (*merge.direct.ASSEMBLIES, *self.extras)
        self.paths = tuple(pack / name for name in self.names)
        for image in self.paths:
            image.write_bytes(image.name.encode())
        self.inputs = {p.name: merge.digest(p) for p in sorted(self.paths)}
        self.inputs["compiler"] = merge.digest(self.compiler)
        self.row = {"folder": "case-0000", "status": "passed", "entries": ["FooCases::Run"], "rows": 5}
        self.report = {"inputs_sha256": self.inputs, "cases": [self.row]}
        self.commands(self.work, self.names)

    def commands(self, work, names, flags=("--trace-images",)):
        args = [arg for name in names for arg in ("--load", "Z:/foreign/runtime/" + name)]
        args.extend(merge.direct.HOST_INPUTS)
        for host, argv in (("plain", args), ("traced", [*flags, *args, "raw.tsv"])):
            command = ["Z:/foreign/" + host + ".exe", *argv]
            (work / (host + ".argv.json")).write_text(json.dumps(command), encoding="utf-8")

    def test_only_local_pack_in_recorded_order(self):
        self.assertEqual(merge.local_images(self.folder, self.report, self.dotnet), self.paths)
        for path in (self.compiler, self.paths[0], self.paths[-1]):
            with self.subTest(name=path.name):
                original = path.read_bytes()
                path.write_bytes(b"changed")
                with self.assertRaisesRegex(ValueError, "compiler mismatch|wrong implementation"):
                    merge.local_images(self.folder, self.report, self.dotnet)
                path.write_bytes(original)
        self.assertEqual(merge.local_images(self.folder, self.report, self.dotnet), self.paths)

    def test_argv_and_pins_are_not_interchangeable(self):
        for names, flags in ((self.names, ()), (self.names, ("--trace-images", "--trace-images")),
                             ((*self.names[:-1], "Unknown.dll"), ("--trace-images",)),
                             ((*reversed(merge.direct.ASSEMBLIES), *self.extras), ("--trace-images",)),
                             (merge.direct.ASSEMBLIES, ("--trace-images",))):
            with self.subTest(names=names, flags=flags):
                self.commands(self.work, names, flags)
                with self.assertRaisesRegex(ValueError, "host .* mismatch"):
                    merge.local_images(self.folder, self.report, self.dotnet)
        for key, pin in (("../Other.dll", "1" * 64), ("Other.dll", "bad"), ("ALPHA.dll", "2" * 64),
                         ("Other.dll", self.inputs["Alpha.dll"])):
            with self.assertRaisesRegex(ValueError, "implementation"):
                merge.extra_images({**self.inputs, key: pin})
        self.commands(self.work, merge.direct.ASSEMBLIES)
        with self.assertRaisesRegex(ValueError, "host argument"):
            merge.load_names(self.work, set())
        self.commands(self.work, merge.direct.ASSEMBLIES, ())
        self.assertEqual(merge.load_names(self.work, set()), tuple(merge.direct.ASSEMBLIES))

    def test_load_order_must_agree_even_in_failed_host_case(self):
        second = self.folder / "case-0001/priority"
        second.mkdir(parents=True)
        self.report["cases"].append({"folder": "case-0001", "status": "failed"})
        self.assertEqual(merge.local_images(self.folder, self.report, self.dotnet), self.paths)
        self.commands(second, (*merge.direct.ASSEMBLIES, *reversed(self.extras)))
        with self.assertRaisesRegex(ValueError, "inconsistent load order"):
            merge.local_images(self.folder, self.report, self.dotnet)

    def test_historical_consumer_is_only_valid_without_extra_dlls(self):
        program = self.folder / "Program.cs"
        program.write_bytes((merge.priority.FIXTURE / "oracle/Program.cs").read_bytes())
        inputs = {**merge.direct.PINNED["win-x64"], "consumer": merge.LEGACY_CONSUMER,
                  "oracle": merge.digest(program), "members.csv": merge.direct.GAP_PIN,
                  "plain": "1" * 64, "traced": "2" * 64, "compiler": "3" * 64, "SRM": "4" * 64}
        report = {**self.report, "inputs_sha256": inputs, "sdk": merge.SDK, "runtime": merge.PACK_VERSION,
                  "scope": "incremental witnesses only", "release_approval": None,
                  "files_sha256": merge.direct.file_hashes(self.folder)}

        def read():
            path = self.folder / "summary.json"
            path.write_text(json.dumps(report), encoding="utf-8")
            return merge.read_batch(self.folder, merge.digest(path))

        self.assertEqual(read(), report)
        self.row["framework_events"] = 0
        with self.assertRaisesRegex(ValueError, "batch consumer"):
            read()
        del self.row["framework_events"]
        inputs["consumer"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "batch consumer"):
            read()
        inputs.update(consumer=merge.LEGACY_CONSUMER, **{"Alpha.dll": self.inputs["Alpha.dll"]})
        with self.assertRaisesRegex(ValueError, "batch consumer"):
            read()
        inputs["consumer"] = merge.digest(merge.priority.FIXTURE / "consumer.c")
        self.assertEqual(read(), report)

    def test_only_application_points_reach_join_and_framework_is_read_only(self):
        app = self.work / "Priority.dll"
        app.write_bytes(b"application")
        source = self.work / "Case.cs"
        source.write_bytes(b"source")
        for path in (self.work, self.folder):
            (path / "Oracle.dll").write_bytes(b"oracle")
        for command in ("reference", "srm", "plain", "traced"):
            merge.direct.save_json(self.work / (command + ".exit.json"), 0)
        log = b"PASS FooCases::Run 5\nNovaCLR priority methods=1 rows=5 exceptions=0\n"
        for command in ("plain", "traced"):
            (self.work / (command + ".err")).write_bytes(b"")
            (self.work / (command + ".out")).write_bytes(log)
        (self.work / "reference.out").write_bytes(f"{merge.PACK_VERSION} 1\n".encode())
        (self.work / "cases.tsv").write_bytes(b"FooCases\tRun\t0\t1\t-1\t-2147483648\t2147483647\n")
        (self.work / "srm.out").write_bytes(b"")
        merge.direct.save_json(self.work.parent / "observed.json", [])
        merge.write_csv(self.work.parent / "sites.csv", merge.direct.SITES, [])
        self.row.update(source="Z:/foreign/Case.cs", source_sha256=merge.digest(source), framework_events=1,
                        observed_sites=0, candidate_witnesses=0)
        point = "FooCases::Run\tIL_0001\t28\t0A000001\tFooCases::Run\t06000001"
        nested = point.replace("FooCases::Run", "Lib::Inner", 1) + "\t" + merge.digest(self.paths[-1]) + "\n"
        (self.work / "raw.tsv").write_bytes((point + "\t" + merge.digest(app) + "\n" + nested).encode())
        framework = self.work / "framework.tsv"
        header = "\t".join((*merge.priority.TRACE, "caller_image")) + "\n"
        framework.write_bytes((header + nested).encode())
        before = merge.direct.file_hashes(self.folder)
        with mock.patch.object(merge.direct, "Image"), mock.patch.object(merge.direct, "check_foreign_site"), \
                mock.patch.object(merge.priority, "join", return_value=([], [])) as join:
            self.assertEqual(merge.replay_case(self.folder, self.row, {}, {}, set(), self.paths), ([], []))
            expected = dict(zip(merge.priority.TRACE, point.split("\t"), strict=True))
            join.assert_called_once_with([], [expected], self.row["entries"])
            self.assertEqual(merge.direct.file_hashes(self.folder), before)
            with self.assertRaisesRegex(ValueError, "framework event count"):
                merge.replay_case(self.folder, {**self.row, "framework_events": 0}, {}, {}, set(), self.paths)
            framework.write_bytes(header.encode())
            with self.assertRaisesRegex(ValueError, "framework trace mismatch"):
                merge.replay_case(self.folder, self.row, {}, {}, set(), self.paths)


if __name__ == "__main__":
    unittest.main()
