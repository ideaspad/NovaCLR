"""Local paired archive controls and three isolated recompilations of the API unit."""
import argparse
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_sdk as sdk  # noqa: E402
import release_rollback as drill  # noqa: E402


class ReleaseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not hasattr(cls, "opts"):
            raise unittest.SkipTest("use test_release_sdk.py with a local build and both pins")
        args = cls.opts
        cls.parser = staticmethod(sdk.pdb_info)
        cls.files = sdk.read(args.build / sdk.SDK, args.sha256, (*sdk.BASE, *sdk.DOCS), sdk.OPTION)
        cls.private = sdk.read(args.build / sdk.PRIVATE, args.symbols_sha256, sdk.SYMBOLS, ("ncr_aot.pdb",))
        sdk.inspect(cls.files, cls.private, args.sha256, sdk.pdb_info)

    def test_wrong_pin(self):
        with self.assertRaisesRegex(ValueError, "wrong ZIP digest"):
            sdk.read(self.opts.build / sdk.SDK, "0" * 64, (*sdk.BASE, *sdk.DOCS), sdk.OPTION)

    def test_private_member(self):
        for name in ("Debug/lib/novaclr.lib", "novaclr.pdb", "private/unit.cpp", "System.Runtime.dll"):
            with self.subTest(name=name):
                target = self.opts.out / (Path(name).name + ".zip")
                altered = self.files | {name: b"extra"}
                pin = sdk.archive(target, altered)
                with self.assertRaisesRegex(ValueError, "unexpected archive members"):
                    sdk.read(target, pin, (*sdk.BASE, *sdk.DOCS), sdk.OPTION)

    def test_mismatched_archive(self):
        with self.assertRaisesRegex(ValueError, "unrelated symbols"):
            sdk.inspect(self.files, self.private, "0" * 64, self.parser)

    def test_wrong_pdb(self):
        if sdk.TOOL not in self.files:
            self.skipTest("requires optional generator")
        wrong = self.private | {"probe.pdb": self.private["ncr_aot.pdb"]}
        with self.assertRaisesRegex(ValueError, "wrong PDB"):
            sdk.inspect(self.files, wrong, self.opts.sha256, self.parser)

    def test_source_drift(self):
        wrong = self.private | {"src/host/api.cpp": b"// stale"}
        with self.assertRaisesRegex(ValueError, "wrong source identity"):
            sdk.inspect(self.files, wrong, self.opts.sha256, self.parser)

    def test_replay_input_mismatch(self):
        count = drill.candidate_inputs(self.opts.source, self.files, self.private)
        self.assertGreater(count, 0)
        wrong = self.private | {"source.sha256": b""}
        with self.assertRaisesRegex(ValueError, "wrong candidate source revision"):
            drill.candidate_inputs(self.opts.source, self.files, wrong)
        bad = self.files | {"include/novaclr/api.h": b"// mismatched"}
        with self.assertRaisesRegex(ValueError, "wrong source copy"):
            drill.candidate_inputs(self.opts.source, bad, self.private)

    def test_installed_drift(self):
        work = self.opts.out / "mixed"
        work.mkdir()
        target = work / "api.h"
        target.write_bytes(self.files["include/novaclr/api.h"])
        hashes = {"api.h": sdk.digest(target.read_bytes())}
        drill.unchanged(work, hashes)
        target.write_bytes(b"// mixed header")
        with self.assertRaisesRegex(ValueError, "extracted SDK changed"):
            drill.unchanged(work, hashes)

    def test_paths(self):
        for encoding in ("utf8", "utf-16le"):
            with self.assertRaisesRegex(ValueError, "private path"):
                sdk.path_check({"unit": r"C:\Users\developer\source.cpp".encode(encoding)})

    def test_debug_and_mapping(self):
        # Recompile one translation unit from the identical sources. The native
        # linker must select that object, not the copy in the original archive.
        args = self.opts
        src = args.source
        self.assertEqual(self.private["src/host/api.cpp"], (src / "src/host/api.cpp").read_bytes())
        records = {}
        for tag, debug, mapping in (("selected", True, True), ("no-z7", False, True),
                                    ("no-map", True, False)):
            work = args.out / tag
            work.mkdir()
            command = ["cl.exe", "/nologo", "/W4", "/WX", "/std:c++17", "/utf-8", "/EHsc",
                       "/O2", "/Ob2", "/DNDEBUG", "/DWIN32", "/D_WINDOWS", "/MD"]
            flags = sdk.mapped(src, work) if mapping else ["/experimental:deterministic"]
            sdk.run(work, "compile", [*command, *flags, *(["/Z7"] if debug else []),
                    "/I" + str(src / "src"), "/I" + str(src / "include"), "/c",
                    src / "src/host/api.cpp", "/Fo:replacement.obj"])
            obj = (work / "replacement.obj").read_bytes()
            if mapping:
                sdk.path_check({"replacement.obj": obj})
            else:
                with self.assertRaisesRegex(ValueError, "path"):
                    sdk.path_check({"replacement.obj": obj})
            (work / "novaclr.lib").write_bytes(self.files[sdk.LIB])
            sdk.run(work, "link", [*command, "/I" + str(src / "include"), "/Z7",
                    sdk.HERE / "release_probe.cpp", "/Fe:probe.exe", "/link", "replacement.obj",
                    "novaclr.lib", "bcrypt.lib", "dbghelp.lib", *sdk.LINK, "/PDB:probe.pdb", "/MAP:probe.map"])
            table = (work / "probe.map").read_bytes()
            self.assertTrue(any(b"ncr_query" in row and b"replacement.obj" in row for row in table.splitlines()))
            line = sdk.run(work, "check", [work / "probe.exe"], (0,) if debug else (3,), True).strip()
            symbol, path, number = line.split(",")
            self.assertEqual(symbol, "ncr_query")
            if debug:
                want = r"X:\NovaCLR\source\src\host\api.cpp" if mapping else str(src / "src/host/api.cpp")
                self.assertEqual(path, want)
                self.assertIn(b"ncr_query", self.private["src/host/api.cpp"].splitlines()[int(number) - 1])
            else:
                self.assertEqual(path, "-")
            records[tag] = dict(debug=debug, mapped=mapping, line=int(number), output=line,
                                sha256=sdk.digest(obj), bytes=len(obj))
        (args.out / "controls.json").write_bytes(sdk.encode(records))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for option in ("source", "build", "out"):
        cli.add_argument("--" + option, required=True, type=lambda p: Path(p).resolve())
    cli.add_argument("--sha256", required=True)
    cli.add_argument("--symbols-sha256", required=True)
    ReleaseTests.opts = cli.parse_args()
    ReleaseTests.opts.out.mkdir()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
