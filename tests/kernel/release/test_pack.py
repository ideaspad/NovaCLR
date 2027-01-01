"""Exercise the SDK checker using a genuine, locally created archive.

python -B tests/kernel/release/test_pack.py --stage R9 --zip FILE.zip --sha256 HEX
python -B -m unittest tests/kernel/release/test_pack.py -v
"""
import argparse
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pack  # noqa: E402


class PackageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not hasattr(cls, "files"):
            raise unittest.SkipTest("run test_pack.py with a local SDK and its recorded digest")

    def test_repack(self):
        self.assertEqual(pack.encode(self.files), self.raw)
        self.assertEqual(set(self.files), pack.names(self.stage, self.files))

    def test_private_contract(self):
        if not pack.extended(self.files):
            return
        for path, reason in ((pack.TOOL, "invalid x64 tool"), (pack.PRIVATE[0], "private header"),
                             (pack.PRIVATE[1], "private header")):
            with self.subTest(path=path):
                files = self.files.copy()
                files["Debug/" + path] = b"wrong bytes"
                files[pack.FULL] = pack.manifest(files)
                with self.assertRaisesRegex(ValueError, reason):
                    pack.validate(files, self.stage)
        for path in ("Release/" + pack.TOOL, "sources/tools/aot/kernel/package.cpp"):
            files = self.files.copy()
            del files[path]
            with self.assertRaisesRegex(ValueError, "package inventory"):
                pack.validate(files, self.stage)
        files = self.files.copy()
        files["Debug/include/novaclr/mixed.h"] = files["Debug/" + pack.PRIVATE[0]]
        with self.assertRaisesRegex(ValueError, "package inventory"):
            pack.validate(files, self.stage)

    def test_stage_fixtures(self):
        if self.stage == "R3":
            return
        for name in ("vm/verify_eh.ps1", "vm/transfer/run.ps1", "vm/transfer/Transfer.cs",
                     "vm/transfer/Reference.cs", "vm/ExceptionReference.cs", "bcl/TypeCases.cs",
                     "ir/ProofCases.cs", "types/DispatchEntry.cs", "gc/pressure_test.cpp",
                     "il/framework_facts_test.cpp"):
            with self.subTest(name=name):
                files = self.files.copy()
                del files["sources/tests/kernel/" + name]
                files[f"{self.stage}-{pack.FULL}"] = pack.manifest(files, "sources/")
                files[pack.FULL] = pack.manifest(files)
                with self.assertRaisesRegex(ValueError, "package inventory"):
                    pack.validate(files, self.stage)

    def test_wrong_pin(self):
        with self.assertRaisesRegex(ValueError, "ZIP SHA-256 mismatch"):
            pack.verify(self.raw, self.stage, "0" * 64)

    def test_r5_fixtures(self):
        if self.stage in ("R3", "R4"):
            return
        for name in ("verify_r5.ps1", "types/verify_closure.ps1", "types/StaticCases.cs", "vm/exception_public.c",
                     "bcl/configuration_reference.ps1", "bcl/MonitorCases.cs",
                     "metadata/ResourceReference.cs", "bcl/array_type_query_test.cpp",
                     "bcl/assignment_test.cpp", "vm/monitor_test.cpp", "vm/transfer/Assignment.cs",
                     "collections/collection_trace.cpp", "collections/Reference.cs",
                     "fill/trace.cpp", "fill/FillCases.cs", "fill/run.ps1",
                     "termination/Termination.cs", "termination/verify_termination.ps1",
                     "vm/local_alloc_test.cpp"):
            with self.subTest(name=name):
                files = self.files.copy()
                del files["sources/tests/kernel/" + name]
                files[f"{self.stage}-{pack.FULL}"] = pack.manifest(files, "sources/")
                files[pack.FULL] = pack.manifest(files)
                with self.assertRaisesRegex(ValueError, "package inventory"):
                    pack.validate(files, self.stage)

    def test_r6_fixtures(self):
        if int(self.stage[1:]) < 6:
            return
        self.require_sources("tests/kernel/compat/r6_consumer.c", "tests/kernel/compat/relink.py",
                             "tests/kernel/static/host.c", "tests/kernel/static/verify.ps1",
                             "tests/kernel/aot/verify_package.ps1", "tests/kernel/mixed/verify.ps1",
                             "tools/aot/kernel/package.cpp", "src/runtime/static_binding.cpp")

    def test_thread_static_fixtures(self):
        if "sources/src/vm/thread_identity.h" in self.files:
            self.require_sources("src/vm/thread_identity.h", "tests/kernel/thread_static/ThreadStorage.cs",
                                 "tests/kernel/thread_static/verify_thread_static.ps1")

    def require_sources(self, *paths):
        for path in paths:
            with self.subTest(path=path):
                files = self.files.copy()
                del files["sources/" + path]
                files[f"{self.stage}-{pack.FULL}"] = pack.manifest(files, "sources/")
                files[pack.FULL] = pack.manifest(files)
                with self.assertRaisesRegex(ValueError, "package inventory"):
                    pack.validate(files, self.stage)

    def test_delegate_inputs(self):
        if "sources/src/prepare/managed_calli.cpp" in self.files:
            self.require_sources("tests/kernel/types/DelegateTargets.cs", "tests/kernel/delegate/Reference.cs",
                                 "tests/kernel/ir/managed_calli_host.c", "tests/kernel/ir/verify_calli.ps1",
                                 "tests/kernel/vm/VolatileFields.cs", "tests/kernel/types/runtime_type_test.cpp")

    def test_r7_fixtures(self):
        if int(self.stage[1:]) < 7:
            return
        self.require_sources("docs/examples/kernel/timer.c", "src/pal/windows_timer.cpp",
                             "src/runtime/cooperative_driver.cpp", "src/threading/completion_queue.cpp",
                             "tests/kernel/threading/gate_heap_test.cpp", "tests/kernel/threading/timer_vm_test.cpp",
                             "tests/kernel/threading/cooperative_initializer_test.cpp",
                             "tests/kernel/threading/cooperative_driver_test.cpp",
                             "tests/kernel/threading/cooperative_managed_test.cpp",
                             "tests/kernel/threading/timer_context_test.cpp",
                             "tests/kernel/threading/verify_cooperative_aot.ps1",
                             "tests/kernel/threading/timer_unsupported.c",
                             "tests/kernel/threading/verify_timer_wasm.py",
                             "tests/kernel/drain/verify.ps1", "tests/kernel/drain/Fault.cs",
                             "tests/kernel/drain/drain.c", "tests/kernel/drain/legacy.c")
        for fragment in (b"/MDd /D_ITERATOR_DEBUG_LEVEL=0", b"drain/verify.ps1", b"-LegacyPrefix",
                         b"--calls", b"--r5-dotnet", b"verify_closure.ps1"):
            self.assertIn(fragment, self.files["README.md"])
        if pack.extended(self.files):
            self.assertIn(b"verify_cooperative_aot.ps1", self.files["README.md"])

    def test_r8_fixtures(self):
        if int(self.stage[1:]) < 8:
            return
        self.require_sources("docs/examples/kernel/values.c", "docs/examples/kernel/ValueCells.cs",
                             "docs/examples/kernel/values.ps1", "docs/examples/kernel/values.md",
                             "src/types/type_identity.h", "src/prepare/write_analysis.cpp",
                             "src/il/write_summary.cpp", "tests/kernel/il/write_application.ps1",
                             "tests/kernel/ir/verify_borrow.ps1", "tests/kernel/static/proof.cpp",
                             "tests/kernel/r5/installed.py", "tests/kernel/r5/test_installed.py",
                             "tests/kernel/gc/reference/WeakReferenceCases.cs",
                             "tests/kernel/gc/reference/WaitCases.cs", "tests/kernel/gc/reference/WaitCases.ps1",
                             "tests/kernel/call_initialization/verify.ps1", "tests/kernel/il/ReceiverWrites.cs",
                             "tests/kernel/arguments/run.py", "tests/kernel/coverage/csharp/host.c",
                             "tests/kernel/error_behavior/run.py", "tests/kernel/r5/pair.py",
                             "tests/kernel/bcl/borrow_queries.ps1", "tests/kernel/bcl/TwinFields.cs",
                             "tests/kernel/bcl/TwinUse.cs", "tests/kernel/gc/verify_deferred.ps1",
                             "tests/kernel/targets/verify_target_layout.py",
                             "tests/kernel/targets/verify_wasm_graph.py")
        self.require_sources("docs/adr/0027-host-values.md", "docs/contracts/host-values.md",
                             "src/runtime/host_values.h", "src/vm/atomic_access.cpp",
                             "tests/kernel/sdk/verify_consumer.ps1", "tests/kernel/sdk/CMakeLists.txt",
                             "tests/kernel/sdk/main.cpp", "tests/kernel/sdk/check.c",
                             "tests/kernel/fill/verify_capabilities.ps1",
                             "tests/kernel/host_values/consumer.c", "tests/kernel/host_values/Values.cs",
                             "tests/kernel/targets/callback/reference.c", "tests/kernel/targets/wasm_static.cpp",
                             "tests/kernel/typed/TypedCases.cs", "tests/kernel/variance/check.cpp",
                             "tests/kernel/integers/narrow/NarrowEmit.cs", "tests/kernel/inventory/Boundaries.cs",
                             "tests/kernel/inventory/selection.csv",
                             "tests/kernel/boxing/nullable/Options.cs", "tests/kernel/coverage/il/test_managed.py",
                             "tests/kernel/coverage/il/frame_windows.ps1",
                             "tests/kernel/tail/run.py", "tests/kernel/typed/verify_handles.ps1")
        for script in (b"sdk/verify_consumer.ps1", b"host_values/reference.ps1", b"host_values/run.ps1"):
            self.assertIn(script, self.files["README.md"])

    def test_r9_fixtures(self):
        if int(self.stage[1:]) < 9:
            return
        self.require_sources("docs/adr/0032-finalization.md",
                             "docs/adr/0033-simd-software.md",
                             "docs/adr/0034-r9-resources.md",
                             "docs/contracts/ABI.md",
                             "docs/contracts/error-codes.md",
                             "tests/kernel/compat/r8_consumer.c", "tests/kernel/compat/r9_consumer.c",
                             "tests/kernel/profile/consumer.c",
                             "tests/kernel/runtime/CwtLifetimeCases.cs",
                             "tests/kernel/runtime/verify_cwt_lifetime.ps1",
                             "tests/kernel/static/borrows_mixed.cpp",
                             "tests/kernel/static/verify_borrows.ps1",
                             "tests/kernel/targets/profile_unsupported.c",
                             "tests/kernel/targets/verify_profile_wasm.py",
                             "tests/kernel/targets/values_unsupported.c",
                             "tests/kernel/targets/verify_values_wasm.py",
                             "tests/kernel/targets/verify_wasm_ctests.py",
                             "tests/kernel/cost/matrix.py",
                             "tests/kernel/cost/matrix_x64_aot.cpp",
                             "tests/kernel/cost/matrix_x64_r9.c",
                             "tests/kernel/cost/matrix_wasm.c",
                             "tests/kernel/cost/matrix_wasm_static.cpp",
                             "tests/kernel/cost/matrix_wasm_runner.cjs",
                             "tests/kernel/cost/test_matrix.py",
                             "tests/kernel/release/wasm_consumer.c",
                             "tests/kernel/release/wasm_consumer.js")
        for fragment in (b"NCR_ApiR9::seal_profile", b"ADR-0033", b"ADR-0034",
                         b"profile/consumer.c",
                         b"verify_profile_wasm.py", b"verify_values_wasm.py",
                         b"verify_wasm_ctests.py", b"verify_borrows.ps1",
                         b"verify_cwt_lifetime.ps1", b"compat/relink.py",
                         b"cost/matrix.py", b"wasm_consumer.{c,js}"):
            self.assertIn(fragment, self.files["README.md"])

    def test_r7_debug_contract(self):
        if int(self.stage[1:]) < 7:
            return
        tests = [
            ("Debug/lib/novaclr.lib", b"_ITERATOR_DEBUG_LEVEL=0", b"_ITERATOR_DEBUG_LEVEL=2",
             "Debug iterator ABI mismatch"),
            ("Debug/lib/cmake/NovaCLR/NovaCLRTargets.cmake", b"COMPILE_LANGUAGE:CXX", b"COMPILE_LANGUAGE:C",
             "Debug C\\+\\+ iterator setting"),
        ]
        for name, previous, replacement, message in tests:
            with self.subTest(name=name):
                files = self.files.copy()
                self.assertIn(previous, files[name])
                files[name] = files[name].replace(previous, replacement)
                files[pack.FULL] = pack.manifest(files)
                with self.assertRaisesRegex(ValueError, message):
                    pack.validate(files, self.stage)

    def test_unlisted_or_unsafe_input(self):
        for name in ("../extra.c", "C:/extra.c", "sources/src/legacy.cpp",
                     "sources/temp.obj", "sources/external/System.Runtime.dll", "readme.md"):
            with self.subTest(name=name):
                stream = io.BytesIO(self.raw)
                with ZipFile(stream, "a") as archive:
                    archive.writestr(name, b"not a member")
                with self.assertRaisesRegex(ValueError, "ZIP inventory"):
                    pack.verify(stream.getvalue(), self.stage)

    def test_missing_member(self):
        files = self.files.copy()
        del files["sources/tests/kernel/reference/verify.ps1"]
        files[pack.FULL] = pack.manifest(files)
        with self.assertRaisesRegex(ValueError, "package inventory"):
            pack.validate(files, self.stage)

    def test_modified_payload(self):
        for name in ("README.md", "sources/CMakeLists.txt", "Release/lib/novaclr.lib"):
            with self.subTest(name=name):
                files = self.files.copy()
                files[name] = files[name][1:]
                with self.assertRaisesRegex(ValueError, "full manifest"):
                    pack.validate(files, self.stage)

    def test_source_manifest(self):
        name = f"{self.stage}-{pack.FULL}"
        original = self.files[name]
        first = original.splitlines(keepends=True)[0]
        for changed in (original + first, original[len(first):], original.replace(b"  ", b"  C:/", 1)):
            files = self.files.copy()
            files[name] = changed
            files[pack.FULL] = pack.manifest(files)
            with self.assertRaisesRegex(ValueError, "source manifest"):
                pack.validate(files, self.stage)

    def test_mixed_installs(self):
        cases = (
            ("Debug/lib/novaclr.lib", self.files["Release/lib/novaclr.lib"], "CRT mismatch"),
            ("Release/include/novaclr/api.h", b"old header", "header mismatch"),
            ("Debug/lib/cmake/NovaCLR/NovaCLRTargets.cmake", b"C:/private", "absolute path"),
            ("Release/lib/cmake/NovaCLR/NovaCLRTargets-release.cmake", b"Debug", "import location"),
            ("consumer/main.c", b"wrong consumer", "copy mismatch"),
        )
        for name, replacement, message in cases:
            with self.subTest(name=name):
                files = self.files.copy()
                files[name] = replacement
                files[pack.FULL] = pack.manifest(files)
                with self.assertRaisesRegex(ValueError, message):
                    pack.validate(files, self.stage)

    def test_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            archive = root / "existing.zip"
            archive.write_bytes(b"existing")
            command = [sys.executable, "-B", pack.__file__, "--stage", self.stage,
                       "--debug", tmp, "--release", tmp, "--out", str(archive)]
            result = subprocess.run(command, capture_output=True, timeout=30, check=False)
            self.assertEqual(result.returncode, 2)
            self.assertIn(b"new .zip", result.stderr)
            with self.assertRaises(FileExistsError):
                pack.extract(self.files, root)
            self.assertEqual(archive.read_bytes(), b"existing")
            self.assertEqual(list(root.iterdir()), [archive])


def _synthetic_package(stage, aot_tool=True):
    """Build a deterministic in-memory archive matching pack.names(stage, aot_tool)."""
    files = {"README.md": pack.instructions(stage, aot_tool)}
    sources = pack.source_names(aot_tool, stage)
    for source in sources:
        files["sources/" + source] = b"synthetic-source:" + source.encode("ascii")
    # Reuse real public header and config/notice bytes for realistic checks.
    for real in ("include/novaclr/api.h", "cmake/NovaCLRConfig.cmake", "LICENSE",
                 "THIRD_PARTY_NOTICES.txt", "tests/kernel/consumer/CMakeLists.txt",
                 "tests/kernel/consumer/main.c"):
        if real in sources:
            files["sources/" + real] = (pack.ROOT / real).read_bytes()
    for path, source in pack.COPIES.items():
        files[path] = files["sources/" + source]
    pe_stub = bytearray(128)
    pe_stub[0:2] = b"MZ"
    pe_stub[60:64] = (64).to_bytes(4, "little")
    pe_stub[64:70] = b"PE\0\0\x64\x86"
    targets_cmake = (
        b'set_target_properties(NovaCLR::novaclr PROPERTIES ' + pack.DEBUG_TARGET + b')\n'
    )
    for cfg, crt in pack.CRT.items():
        lib = b"!<arch>\n/DEFAULTLIB:RuntimeLibrary=" + crt + b"\n"
        if cfg == "Debug":
            lib += b"_ITERATOR_DEBUG_LEVEL=0\n"
        files[f"{cfg}/include/novaclr/api.h"] = files["sources/include/novaclr/api.h"]
        files[f"{cfg}/lib/novaclr.lib"] = lib
        files[f"{cfg}/{pack.PACKAGE}/NovaCLRConfig.cmake"] = files["sources/cmake/NovaCLRConfig.cmake"]
        files[f"{cfg}/{pack.PACKAGE}/NovaCLRTargets.cmake"] = targets_cmake
        files[f"{cfg}/{pack.PACKAGE}/NovaCLRTargets-{cfg.lower()}.cmake"] = (
            f'IMPORTED_LOCATION_{cfg.upper()} "${{_IMPORT_PREFIX}}/lib/novaclr.lib"\n'
        ).encode("ascii")
        if aot_tool:
            files[f"{cfg}/{pack.TOOL}"] = bytes(pe_stub)
            for priv in pack.PRIVATE:
                files[f"{cfg}/{priv}"] = files[f"sources/src/aot/{Path(priv).name}"]
    files[f"{stage}-{pack.FULL}"] = pack.manifest(files, "sources/")
    files[pack.FULL] = pack.manifest(files)
    return files


class R9StageUnitTests(unittest.TestCase):
    def test_r8_unchanged_and_r9_superset(self):
        r8 = pack.source_names(aot_tool=True, stage="R8")
        r9 = pack.source_names(aot_tool=True, stage="R9")
        self.assertTrue(r8 < r9)
        expected_r9_only = {
            "docs/adr/0032-finalization.md",
            "docs/adr/0033-simd-software.md",
            "docs/adr/0034-r9-resources.md",
            "docs/contracts/ABI.md",
            "docs/contracts/error-codes.md",
            "tests/kernel/compat/r8_consumer.c",
            "tests/kernel/compat/r9_consumer.c",
            "tests/kernel/profile/consumer.c",
            "tests/kernel/runtime/CwtLifetimeCases.cs",
            "tests/kernel/runtime/verify_cwt_lifetime.ps1",
            "tests/kernel/static/borrows_mixed.cpp",
            "tests/kernel/static/verify_borrows.ps1",
            "tests/kernel/targets/profile_unsupported.c",
            "tests/kernel/targets/verify_profile_wasm.py",
            "tests/kernel/targets/values_unsupported.c",
            "tests/kernel/targets/verify_values_wasm.py",
            "tests/kernel/targets/verify_wasm_ctests.py",
            "tests/kernel/cost/matrix.py",
            "tests/kernel/cost/matrix_x64_aot.cpp",
            "tests/kernel/cost/matrix_x64_r9.c",
            "tests/kernel/cost/matrix_wasm.c",
            "tests/kernel/cost/matrix_wasm_static.cpp",
            "tests/kernel/cost/matrix_wasm_runner.cjs",
            "tests/kernel/cost/test_matrix.py",
            "tests/kernel/release/wasm_consumer.c",
            "tests/kernel/release/wasm_consumer.js",
        }
        for path in expected_r9_only:
            self.assertNotIn(path, r8, f"R8 layout must stay unchanged: {path}")
            self.assertIn(path, r9, f"R9 layout missing required source: {path}")
        self.assertEqual(r9 - r8, expected_r9_only)
        self.assertFalse(any(p.startswith("tests/kernel/surface/") for p in r9),
                         "tests/kernel/surface/ must stay repo-only")
        for path in r9:
            self.assertTrue((pack.ROOT / path).is_file(), f"Missing R9 source on disk: {path}")

    def test_r9_roundtrip_and_negative_controls(self):
        r9_files = _synthetic_package("R9", aot_tool=True)
        r9_raw = pack.encode(r9_files)
        r9_sha = pack.digest(r9_raw)
        verified = pack.verify(r9_raw, "R9", r9_sha)
        self.assertEqual(set(verified), set(r9_files))
        self.assertIn(b"NCR_ApiR9::seal_profile", verified["README.md"])
        self.assertIn(b"ADR-0033", verified["README.md"])
        self.assertIn(b"ADR-0034", verified["README.md"])
        self.assertIn(b"cost/matrix.py", verified["README.md"])
        self.assertIn(b"wasm_consumer.{c,js}", verified["README.md"])
        self.assertNotIn(b"NCR_ApiR9::seal_profile", pack.instructions("R8", True))
        self.assertNotIn(b"ADR-0033", pack.instructions("R8", True))
        self.assertNotIn(b"ADR-0034", pack.instructions("R8", True))

        # Cross-stage rejection: R9 archive must fail R8 verify and vice versa.
        with self.assertRaisesRegex(ValueError, "ZIP inventory"):
            pack.verify(r9_raw, "R8", r9_sha)
        r8_raw = pack.encode(_synthetic_package("R8", aot_tool=True))
        with self.assertRaisesRegex(ValueError, "ZIP inventory"):
            pack.verify(r8_raw, "R9", pack.digest(r8_raw))

        # Dropping any Wave 8/10/11/13 standalone fixture or R9 ADR must fail R9 validation.
        for path in ("docs/adr/0033-simd-software.md",
                     "docs/adr/0034-r9-resources.md",
                     "tests/kernel/profile/consumer.c", "tests/kernel/compat/r9_consumer.c",
                     "tests/kernel/targets/verify_profile_wasm.py",
                     "tests/kernel/targets/values_unsupported.c",
                     "tests/kernel/targets/verify_values_wasm.py",
                     "tests/kernel/targets/verify_wasm_ctests.py",
                     "tests/kernel/runtime/verify_cwt_lifetime.ps1",
                     "tests/kernel/static/verify_borrows.ps1",
                     "tests/kernel/cost/matrix.py",
                     "tests/kernel/cost/matrix_x64_aot.cpp",
                     "tests/kernel/cost/matrix_x64_r9.c",
                     "tests/kernel/cost/matrix_wasm.c",
                     "tests/kernel/cost/matrix_wasm_static.cpp",
                     "tests/kernel/cost/matrix_wasm_runner.cjs",
                     "tests/kernel/cost/test_matrix.py",
                     "tests/kernel/release/wasm_consumer.c",
                     "tests/kernel/release/wasm_consumer.js"):
            with self.subTest(missing=path):
                damaged = r9_files.copy()
                del damaged["sources/" + path]
                damaged[f"R9-{pack.FULL}"] = pack.manifest(damaged, "sources/")
                damaged[pack.FULL] = pack.manifest(damaged)
                with self.assertRaisesRegex(ValueError, "package inventory"):
                    pack.validate(damaged, "R9")

    def test_rules_driven_wave11_pickup_and_surface_excluded(self):
        # Once rules.py registers Wave 11 production units and FRAMEWORK_TESTS,
        # pack.source_names() automatically includes them while keeping surface/ repo-only.
        with mock.patch.dict(
            pack.rules.UNITS,
            {"src/prepare/stack_struct_view.cpp": {"src/prepare/stack_struct_view.h"}},
        ), mock.patch.dict(
            pack.rules.FRAMEWORK_TESTS,
            {
                "stack_struct_view": "bcl/stack_struct_view_test.cpp",
                "array_assign_cast": "bcl/array_assign_cast_test.cpp",
                "identity_volatile": "bcl/identity_volatile_test.cpp",
            },
        ):
            r9 = pack.source_names(aot_tool=True, stage="R9")
            for path in (
                "src/prepare/stack_struct_view.h",
                "src/prepare/stack_struct_view.cpp",
                "tests/kernel/bcl/stack_struct_view_test.cpp",
                "tests/kernel/bcl/array_assign_cast_test.cpp",
                "tests/kernel/bcl/identity_volatile_test.cpp",
            ):
                self.assertIn(path, r9)
                self.assertTrue((pack.ROOT / path).is_file(), f"Missing Wave 11 file on disk: {path}")
            self.assertFalse(any(p.startswith("tests/kernel/surface/") for p in r9))

    def test_rules_driven_wave13_pickup_and_surface_excluded(self):
        # Wave 13 production units and FRAMEWORK_TESTS registered in rules.py
        # are automatically included by pack.source_names() while surface/ stays repo-only.
        with mock.patch.dict(
            pack.rules.UNITS,
            {
                "src/bcl/net10/simd_views.cpp": {"src/bcl/net10/simd_views.h"},
                "src/bcl/net10/matrix_views.cpp": {"src/bcl/net10/matrix_views.h"},
                "src/bcl/net10/resource_services.cpp": {"src/bcl/net10/resource_services.h"},
            },
        ), mock.patch.dict(
            pack.rules.FRAMEWORK_TESTS,
            {
                "simd_core": "bcl/simd_core_test.cpp",
                "matrix_views": "bcl/matrix_views_test.cpp",
                "r9_manifest_resources": "bcl/r9_manifest_resources_test.cpp",
            },
        ):
            r9 = pack.source_names(aot_tool=True, stage="R9")
            for path in (
                "src/bcl/net10/simd_views.h",
                "src/bcl/net10/simd_views.cpp",
                "src/bcl/net10/matrix_views.h",
                "src/bcl/net10/matrix_views.cpp",
                "src/bcl/net10/resource_services.h",
                "src/bcl/net10/resource_services.cpp",
                "tests/kernel/bcl/simd_core_test.cpp",
                "tests/kernel/bcl/matrix_views_test.cpp",
                "tests/kernel/bcl/r9_manifest_resources_test.cpp",
            ):
                self.assertIn(path, r9)
                self.assertTrue((pack.ROOT / path).is_file(), f"Missing Wave 13 file on disk: {path}")
            self.assertFalse(any(p.startswith("tests/kernel/surface/") for p in r9))

    def test_rules_extras_overlap_deduplicated(self):
        # frame_borrow_test.cpp & arg_iterator_test.cpp live in R8_EXTRAS["typed"] and may also
        # be registered in rules.TESTS / rules.FRAMEWORK_TESTS; pack must deduplicate cleanly.
        with mock.patch.dict(pack.rules.TESTS, {"frame_borrow": "typed/frame_borrow_test.cpp"}), \
             mock.patch.dict(pack.rules.FRAMEWORK_TESTS, {"arg_iterator": "typed/arg_iterator_test.cpp"}):
            for stage in ("R8", "R9"):
                with self.subTest(stage=stage):
                    expected = pack.names(stage, aot_tool=True)
                    self.assertEqual(len(expected), len({p.casefold() for p in expected}))
                    self.assertIn("sources/tests/kernel/typed/frame_borrow_test.cpp", expected)
                    self.assertIn("sources/tests/kernel/typed/arg_iterator_test.cpp", expected)
                    raw = pack.encode(_synthetic_package(stage, aot_tool=True))
                    with ZipFile(io.BytesIO(raw)) as archive:
                        listed = archive.namelist()
                        self.assertEqual(len(listed), len(set(listed)))
                        self.assertEqual(set(listed), expected)
                    pack.verify(raw, stage, pack.digest(raw))

    def test_historic_stages_preserved(self):
        with self.assertRaisesRegex(ValueError, "R8 or R9"):
            pack.collect("R7", {})
        with self.assertRaisesRegex(ValueError, "historical ZIP inventory"):
            pack.names("R7", ("README.md",))
        with self.assertRaisesRegex(ValueError, "R8 or R9"):
            pack.collect("R10", {})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", required=True)
    parser.add_argument("--zip", required=True, type=Path)
    parser.add_argument("--sha256", required=True)
    options = parser.parse_args()
    PackageTests.stage = options.stage
    PackageTests.raw = options.zip.read_bytes()
    PackageTests.files = pack.verify(PackageTests.raw, options.stage, options.sha256)
    unittest.main(argv=[sys.argv[0]], verbosity=2)
