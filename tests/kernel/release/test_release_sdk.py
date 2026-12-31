"""Local paired archive controls and three isolated recompilations of the API unit."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_sdk as sdk  # noqa: E402
import release_rollback as drill  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parents[3]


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


def _synthetic_wasm_files(root, unit_paths=None):
    if unit_paths is None:
        unit_paths = sorted(sdk.wasm_units_from_rules(root))
    api_bytes = (root / "include/novaclr/api.h").read_bytes()
    lib_bytes = b"!<arch>\n/NovaCLR/source/src/host/api.cpp\n"
    manifest_rows = [f"{sdk.digest(api_bytes)}  include/novaclr/api.h\n"]
    for idx, unit in enumerate(unit_paths):
        manifest_rows.append(f"{idx:064x}  {unit}\n")
    source_manifest = "".join(sorted(manifest_rows)).encode("utf8")
    notices = (sdk.HERE / "release_notices.txt").read_bytes() + b"\n" + (root / "THIRD_PARTY_NOTICES.txt").read_bytes()
    files = {
        "include/novaclr/api.h": api_bytes,
        sdk.WASM_LIB: lib_bytes,
        "lib/cmake/NovaCLR/NovaCLRConfig.cmake": (root / "cmake/NovaCLRConfig.cmake").read_bytes(),
        "lib/cmake/NovaCLR/NovaCLRTargets.cmake": b"add_library(NovaCLR::novaclr STATIC IMPORTED)\n",
        "lib/cmake/NovaCLR/NovaCLRTargets-release.cmake": b'set_target_properties(NovaCLR::novaclr PROPERTIES IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/lib/libnovaclr.a")\n',
        "consumer/wasm_consumer.c": (root / "tests/kernel/release/wasm_consumer.c").read_bytes(),
        "consumer/wasm_consumer.js": (root / "tests/kernel/release/wasm_consumer.js").read_bytes(),
        "LICENSE": (root / "LICENSE").read_bytes(),
        "THIRD_PARTY_NOTICES.txt": notices,
        "README.txt": sdk.WASM_README,
        "source.sha256": source_manifest,
        "release.json": sdk.encode({
            "configuration": "Release",
            "target": "wasm32",
            "published": False,
            "aot_tool": False,
            "emscripten": "emcc 3.1.56",
            "pack_version": "10.0.16",
            "objects": len(unit_paths),
            "c_exports": ["ncr_query"],
            "source_manifest": sdk.digest(source_manifest),
            "header": sdk.digest(api_bytes),
            "library": sdk.digest(lib_bytes),
        }),
    }
    return files


class Wasm32ReleaseUnitTests(unittest.TestCase):
    def test_wasm32_archive_roundtrip_and_negative_controls(self):
        units = sorted(sdk.wasm_units_from_rules(REPO_ROOT))
        files = _synthetic_wasm_files(REPO_ROOT, units)
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            target = work / sdk.WASM_SDK
            pin = sdk.archive(target, files.copy())
            loaded = sdk.read(target, pin, (*sdk.WASM_BASE, *sdk.WASM_DOCS), ())
            rel = sdk.inspect_wasm(loaded)
            self.assertEqual(rel["target"], "wasm32")
            self.assertIs(rel["published"], False)
            self.assertEqual(rel["objects"], len(units))
            self.assertEqual(rel["c_exports"], ["ncr_query"])

            # Dynamic object count works seamlessly for expanded unit graphs (e.g., 105 -> 106).
            expanded_units = [*units, "src/prepare/synthetic_extra_unit.cpp"]
            expanded_files = _synthetic_wasm_files(REPO_ROOT, expanded_units)
            expanded_rel = sdk.inspect_wasm(expanded_files)
            self.assertEqual(expanded_rel["objects"], len(expanded_units))

            # Prefix-map flags quote paths containing spaces cleanly.
            spaced_flags = sdk.wasm_prefix_flags(
                Path(r"C:\My Repo\NovaCLR"),
                Path(r"C:\Build Dir\out"),
                Path(r"C:\Program Files\dotnet\packs"),
            )
            self.assertIn('"-ffile-prefix-map=C:/Program Files/dotnet/packs=/NovaCLR/packs"', spaced_flags)
            self.assertIn('"-ffile-prefix-map=C:\\My Repo\\NovaCLR=/NovaCLR/source"', spaced_flags)

            # 1. Wrong ZIP pin rejected.
            with self.assertRaisesRegex(ValueError, "wrong ZIP digest"):
                sdk.read(target, "0" * 64, (*sdk.WASM_BASE, *sdk.WASM_DOCS), ())

            # 2. Extra / forbidden members rejected.
            for forbidden in ("lib/novaclr.lib", "bin/ncr_aot.exe", "Debug/lib/libnovaclr.a",
                              "probe.pdb", "System.Private.CoreLib.dll"):
                with self.subTest(forbidden=forbidden):
                    bad_zip = work / (Path(forbidden).name + ".zip")
                    bad_pin = sdk.archive(bad_zip, files | {forbidden: b"bad"})
                    with self.assertRaisesRegex(ValueError, "unexpected archive members"):
                        sdk.read(bad_zip, bad_pin, (*sdk.WASM_BASE, *sdk.WASM_DOCS), ())

            # 3. Private path markers inside libnovaclr.a or CMake targets rejected.
            for enc in ("utf8", "utf-16le"):
                bad_lib = files | {sdk.WASM_LIB: b"!<arch>\n" + r"C:\Users\dev\api.cpp".encode(enc)}
                with self.assertRaisesRegex(ValueError, "private path"):
                    sdk.inspect_wasm(bad_lib)
            bad_cmake = files | {"lib/cmake/NovaCLR/NovaCLRTargets.cmake": b"E:/NoveCLR/lib/libnovaclr.a"}
            with self.assertRaisesRegex(ValueError, "absolute path"):
                sdk.inspect_wasm(bad_cmake)

            # 4. Metadata tampering rejected (published, objects count/bool, c_exports, target).
            for key, bad_val in (("published", True), ("objects", len(units) - 1), ("objects", True),
                                 ("c_exports", ["ncr_query", "extra_c"]), ("target", "win-x64")):
                with self.subTest(key=key, bad_val=bad_val):
                    meta = json.loads(files["release.json"])
                    meta[key] = bad_val
                    with self.assertRaisesRegex(ValueError, "wrong wasm32 release configuration"):
                        sdk.inspect_wasm(files | {"release.json": sdk.encode(meta)})

            # 5. source.sha256 with zero src/*.cpp units rejected.
            empty_units_manifest = (sdk.digest(files["include/novaclr/api.h"]) + "  include/novaclr/api.h\n").encode()
            with self.assertRaisesRegex(ValueError, "no src/\\*\\.cpp units"):
                sdk.inspect_wasm(files | {"source.sha256": empty_units_manifest})

            # 6. Missing licensing scope rejected.
            with self.assertRaisesRegex(ValueError, "licensing scope"):
                sdk.inspect_wasm(files | {"THIRD_PARTY_NOTICES.txt": b"approved"})

            # 7. CLI rejects --wasm32 combined with --aot-tool AND rejects missing --packs/--cases without creating --out.
            bad_combo_out = work / "bad-combo"
            proc = subprocess.run(
                [sys.executable, "-B", str(Path(sdk.__file__)), "build", "--wasm32", "--aot-tool",
                 "--source", str(REPO_ROOT), "--out", str(bad_combo_out)],
                capture_output=True, text=True, check=False,
            )
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("--aot-tool", proc.stderr)
            self.assertFalse(bad_combo_out.exists())

            missing_packs_out = work / "missing-packs"
            proc2 = subprocess.run(
                [sys.executable, "-B", str(Path(sdk.__file__)), "build", "--wasm32",
                 "--source", str(REPO_ROOT), "--out", str(missing_packs_out)],
                capture_output=True, text=True, check=False,
            )
            self.assertNotEqual(proc2.returncode, 0)
            self.assertIn("--packs", proc2.stderr)
            self.assertFalse(missing_packs_out.exists())


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for option in ("source", "build", "out"):
        cli.add_argument("--" + option, required=True, type=lambda p: Path(p).resolve())
    cli.add_argument("--sha256", required=True)
    cli.add_argument("--symbols-sha256", required=True)
    ReleaseTests.opts = cli.parse_args()
    ReleaseTests.opts.out.mkdir()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
