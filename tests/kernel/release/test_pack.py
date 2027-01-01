"""Exercise the SDK checker using a genuine, locally created archive.

python -B tests/kernel/release/test_pack.py --stage R9 --zip FILE.zip --sha256 HEX
python -B -m unittest tests/kernel/release/test_pack.py -v
"""
import argparse
import csv
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pack  # noqa: E402
import product  # noqa: E402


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
                             "docs/adr/0035-r9-platform-sync.md",
                             "docs/contracts/ABI.md",
                             "docs/contracts/error-codes.md",
                             "docs/design/037-r9-platform-sync.md",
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
                             "tests/kernel/targets/verify_wasm_simd.py",
                             "tests/kernel/targets/wasm_simd_test.cpp",
                             "tests/kernel/cost/matrix.py",
                             "tests/kernel/cost/matrix_x64_aot.cpp",
                             "tests/kernel/cost/matrix_x64_r9.c",
                             "tests/kernel/cost/matrix_wasm.c",
                             "tests/kernel/cost/matrix_wasm_static.cpp",
                             "tests/kernel/cost/matrix_wasm_runner.cjs",
                             "tests/kernel/cost/test_matrix.py",
                             "tests/kernel/release/wasm_consumer.c",
                             "tests/kernel/release/wasm_consumer.js",
                             *pack.WAVE14_COMPAT_SOURCES)
        for fragment in (b"NCR_ApiR9::seal_profile", b"ADR-0033", b"ADR-0034", b"ADR-0035",
                         b"profile/consumer.c",
                         b"verify_profile_wasm.py", b"verify_values_wasm.py",
                         b"verify_wasm_ctests.py", b"verify_wasm_simd.py",
                         b"verify_borrows.ps1",
                         b"verify_cwt_lifetime.ps1", b"compat/relink.py",
                         b"cost/matrix.py", b"wasm_consumer.c", b"wasm_consumer.js"):
            self.assertIn(fragment, self.files["README.md"])
        self.assertNotIn(b"wasm_consumer.{c,js}", self.files["README.md"])

    def test_standalone_extracted_zip_replay(self):
        if int(self.stage[1:]) < 8:
            return
        _verify_standalone_extracted_zip(self, self.files, self.stage)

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


def _synthetic_package(stage, aot_tool=True, real_sources=False):
    """Build a deterministic in-memory archive matching pack.names(stage, aot_tool)."""
    files = {"README.md": pack.instructions(stage, aot_tool)}
    sources = pack.source_names(aot_tool, stage)
    for source in sources:
        if real_sources:
            files["sources/" + source] = (pack.ROOT / source).read_bytes()
        else:
            files["sources/" + source] = b"synthetic-source:" + source.encode("ascii")
    # Reuse real public header and config/notice bytes for realistic checks.
    if not real_sources:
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


_EXTRA_CIL_OPCODES = {
    0x0001: ("break", "InlineNone"),
    0x0027: ("jmp", "InlineMethod"),
    0x0070: ("cpobj", "InlineType"),
    0x0089: ("conv.ovf.u8.un", "InlineNone"),
    0x00C2: ("refanyval", "InlineType"),
    0x00C3: ("ckfinite", "InlineNone"),
    0x00C6: ("mkrefany", "InlineType"),
    0xFE00: ("arglist", "InlineNone"),
    0xFE09: ("ldarg", "InlineVar"),
    0xFE0A: ("ldarga", "InlineVar"),
    0xFE0B: ("starg", "InlineVar"),
    0xFE0C: ("ldloc", "InlineVar"),
    0xFE0D: ("ldloca", "InlineVar"),
    0xFE0E: ("stloc", "InlineVar"),
    0xFE14: ("tail.", "InlineNone"),
    0xFE19: ("no.", "ShortInlineI"),
}

_REF_FIELDS_SOURCES = (
    "sources/tests/kernel/bcl/ref_fields.ps1",
    "sources/tests/kernel/bcl/RefFields.cs",
    "sources/tests/kernel/bcl/RefFieldsReference.cs",
    "sources/tests/kernel/bcl/NullableBorrows.cs",
    "sources/tests/kernel/bcl/NullableBorrowsReference.cs",
    "sources/tests/kernel/bcl/null_borrows_test.cpp",
    "sources/tests/kernel/bcl/TwinFields.cs",
    "sources/tests/kernel/bcl/TwinUse.cs",
    "sources/tests/kernel/novel/novel.c",
    "sources/tests/kernel/framework/process.ps1",
)


def _cil_operand(code):
    if code in (0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13):
        return "ShortInlineVar"
    if code in (0x1F, 0xFE12, 0xFE19):
        return "ShortInlineI"
    if code == 0x20:
        return "InlineI"
    if code == 0x21:
        return "InlineI8"
    if code == 0x22:
        return "ShortInlineR"
    if code == 0x23:
        return "InlineR"
    if code in (0x27, 0x28, 0x6F, 0x73, 0xFE06, 0xFE07):
        return "InlineMethod"
    if code == 0x29:
        return "InlineSig"
    if (0x2B <= code <= 0x37) or code == 0xDE:
        return "ShortInlineBrTarget"
    if (0x38 <= code <= 0x44) or code == 0xDD:
        return "InlineBrTarget"
    if code == 0x45:
        return "InlineSwitch"
    if code == 0x72:
        return "InlineString"
    if 0x7B <= code <= 0x80:
        return "InlineField"
    if code == 0xD0:
        return "InlineTok"
    if code in (0x70, 0x71, 0x74, 0x75, 0x79, 0x81, 0x8C, 0x8D, 0x8F, 0xA3, 0xA4, 0xA5,
                0xC2, 0xC6, 0xFE15, 0xFE16, 0xFE1C):
        return "InlineType"
    if 0xFE09 <= code <= 0xFE0E:
        return "InlineVar"
    return "InlineNone"


def _carrier_trace(name, sites, result):
    fixed = {
        "kernel0": [0, 1, 2, 14, 15],
        "kernel1": [0, 1, 2, 4, 5, 7, 9, 10],
        "kernel2": [0, 1, 2, 4, 5, 7, 11, 13],
        "probe0": [0, 1, 2, 4, 5],
        "probe1": [0, 1, 2, 6, 7, 8, 12, 13],
        "probe2": [0, 1, 2, 6, 7, 8, 10, 11],
    }
    if name in fixed:
        return fixed[name]
    if name.startswith("branch_") and name.count("_") == 2:
        # Layout: <head> <branch +2> 16 2A 17 2A
        if result == 0:
            return [at for at, _ in sites[:-2]]
        return [at for at, _ in sites[:-4]] + [at for at, _ in sites[-2:]]
    return [at for at, _ in sites]


def _write_synthetic_il_report(lock_path, report_dir, measure_mod):
    """Build a schema-exact TEST-051 report using measure.py's own rules (no dotnet/cl needed)."""
    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    scan = lock["scan"]["il"]
    catalog = {
        int(op["encoding"], 16): [name, _cil_operand(int(op["encoding"], 16))]
        for name, op in scan["opCodes"].items()
    }
    for code, pair in _EXTRA_CIL_OPCODES.items():
        catalog.setdefault(code, list(pair))
    cases = measure_mod.carriers(catalog)
    lines = [f"bodies\t{scan['bodies']}"]
    for op in scan["opCodes"].values():
        lines.append(f"decoded\t{int(op['encoding'], 16)}\t{op['count']}")
    statics_tok, statics_il = measure_mod.IMAGES["Statics"]
    bump_tok, bump_il = measure_mod.IMAGES["Bump"]
    statics_sites = measure_mod.positions(statics_il, catalog)
    bump_sites = measure_mod.positions(bump_il, catalog)
    statics_checked = ",".join(str(at) for at, _ in statics_sites) + ","
    bump_checked = ",".join(str(at) for at, _ in bump_sites) + ","
    lines.append(f"closed\t1\t{statics_tok}\t{statics_il}\t{statics_checked}")
    lines.append(f"closed\t2\t{bump_tok}\t{bump_il}\t{bump_checked}")
    lines.append(f"closed\t3\t{bump_tok}\t{bump_il}\t{bump_checked}")
    call_order = iter((2, 3, 2))
    invoke_path = []
    for at, code in statics_sites:
        invoke_path.append(f"1:{at}")
        if code == 0x28:
            target = next(call_order)
            invoke_path.extend(f"{target}:{pc}" for pc, _ in bump_sites)
    invoke_trace = ",".join(invoke_path) + ","
    lines.append(f"invoke\t112\t{invoke_trace}")
    lines.append(f"invoke\t324\t{invoke_trace}")
    for name, (source, _args, stage, expected) in cases.items():
        token, raw = measure_mod.IMAGES.get(source, (0, source))
        if stage == "decode_invalid":
            lines.append(f"case\t{name}\t{token}\t{raw}\t\t\t\tdecode_invalid\t{expected}")
            continue
        sites = measure_mod.positions(raw, catalog)
        decoded = ",".join(f"{at}:{op}" for at, op in sites) + ","
        if stage in ("run", "optional"):
            checked = ",".join(str(at) for at, _ in sites) + ","
            trace = ",".join(str(at) for at in _carrier_trace(name, sites, expected)) + ","
            lines.append(f"case\t{name}\t{token}\t{raw}\t{decoded}\t{checked}\t{trace}\trun\t{expected}")
        else:
            lines.append(f"case\t{name}\t{token}\t{raw}\t{decoded}\t\t\t{stage}\t{expected}")
    observed = "\n".join(lines) + "\n"
    static, records = measure_mod.reconcile(catalog, scan, cases, observed)
    rows = measure_mod.report(catalog, scan, static, records)
    report_dir.mkdir(parents=True, exist_ok=True)
    with (report_dir / "opcodes.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    (report_dir / "observed.tsv").write_bytes(observed.encode("ascii"))
    raw_sha = hashlib.sha256(observed.encode("ascii")).hexdigest()
    (report_dir / "summary.json").write_text(
        json.dumps({"rawSha256": raw_sha}, indent=2) + "\n", encoding="utf-8", newline="\n"
    )


def _clean_env():
    env = os.environ.copy()
    env.pop("PYTHONPATH", None)
    return env


def _verify_standalone_extracted_zip(test_case, files, stage, alt_compat_root=None):
    """Extract a ZIP completely outside the repository and replay standalone scripts."""
    with tempfile.TemporaryDirectory(prefix=f"novaclr-standalone-{stage.lower()}-") as tmp:
        extracted = Path(tmp) / "sdk"
        pack.extract(files, extracted)
        test_case.assertFalse(
            extracted.resolve().is_relative_to(pack.ROOT.resolve()),
            "isolated extraction directory must lie outside the repository",
        )
        env = _clean_env()
        # 1. Verify ref_fields.ps1 and companion fixture sources are present inside the extracted ZIP.
        for rel in _REF_FIELDS_SOURCES:
            target = extracted / rel
            test_case.assertTrue(target.is_file() and target.stat().st_size > 0,
                                 f"missing standalone ref_fields source: {rel}")

        # 2. Verify collect.py and upstream.py import cleanly from the extracted ZIP (no repo fallback).
        expect_compat = int(stage[1:]) >= 9
        probe_code = (
            "import pathlib, sys\n"
            "root = pathlib.Path(sys.argv[1]).resolve()\n"
            "expect_compat = sys.argv[2] == '1'\n"
            "inv = root / 'sources/tests/kernel/inventory'\n"
            "sys.path.insert(0, str(inv))\n"
            "import collect, upstream\n"
            "assert pathlib.Path(collect.__file__).resolve().is_relative_to(root)\n"
            "assert pathlib.Path(upstream.__file__).resolve().is_relative_to(root)\n"
            "files, units, excluded = upstream.selection(True)\n"
            "assert len(units) == 23 and len(excluded) == 20 and sum(len(u[2]) for u in units) == 24\n"
            "if expect_compat:\n"
            "    assert collect.public is not None and collect.protected is not None\n"
            "    assert collect.verify_runtime is not None and upstream.public is collect.public\n"
            "    for mod_path in (\n"
            "        collect.public.__file__,\n"
            "        collect.protected.__file__,\n"
            "        collect.verify_runtime.__globals__['__file__'],\n"
            "    ):\n"
            "        assert pathlib.Path(mod_path).resolve().is_relative_to(root), mod_path\n"
            "else:\n"
            "    assert collect.public is None and upstream.public is None\n"
            "print('IMPORTS_OK')\n"
        )
        proc = subprocess.run(
            [sys.executable, "-B", "-c", probe_code, str(extracted), "1" if expect_compat else "0"],
            cwd=str(extracted), env=env, capture_output=True, text=True, timeout=30, check=False,
        )
        test_case.assertEqual(proc.returncode, 0, f"{stage} import probe failed: {proc.stderr}")
        test_case.assertIn("IMPORTS_OK", proc.stdout)

        # 3. Verify --help succeeds cleanly for all 4 scripts from the extracted ZIP.
        for rel in (
            "sources/tests/kernel/inventory/collect.py",
            "sources/tests/kernel/inventory/upstream.py",
            "sources/tests/kernel/coverage/il/measure.py",
            "sources/tests/kernel/coverage/il/test_measure.py",
        ):
            help_proc = subprocess.run(
                [sys.executable, "-B", str(extracted / rel), "--help"],
                cwd=str(extracted), env=env, capture_output=True, text=True, timeout=30, check=False,
            )
            test_case.assertEqual(help_proc.returncode, 0, f"{rel} --help failed: {help_proc.stderr}")

        # 4. Execute test_measure.py against a real schema-exact 219-opcode TEST-051 report.
        il_dir = str(extracted / "sources/tests/kernel/coverage/il")
        report_dir = Path(tmp) / "il-report"
        lock_source = (
            extracted / "sources/tests/compat/il/win-x64-10.0.14.json"
            if expect_compat
            else (alt_compat_root or pack.ROOT) / "tests/compat/il/win-x64-10.0.14.json"
        )
        # Import extracted measure.py in-process only after removing any stale entry.
        saved_path = sys.path[:]
        saved_measure = sys.modules.pop("measure", None)
        try:
            sys.path.insert(0, il_dir)
            import measure as extracted_measure  # noqa: E402
            _write_synthetic_il_report(lock_source, report_dir, extracted_measure)
        finally:
            sys.path[:] = saved_path
            sys.modules.pop("measure", None)
            if saved_measure is not None:
                sys.modules["measure"] = saved_measure

        test_measure_script = extracted / "sources/tests/kernel/coverage/il/test_measure.py"
        if expect_compat:
            replay_proc = subprocess.run(
                [sys.executable, "-B", str(test_measure_script), str(report_dir)],
                cwd=str(extracted), env=env, capture_output=True, text=True, timeout=30, check=False,
            )
            test_case.assertEqual(replay_proc.returncode, 0,
                                  f"{stage} standalone test_measure.py failed: {replay_proc.stderr}")
            test_case.assertIn("TEST-051 replay passed, 11 mutations rejected, restored sample passed",
                               replay_proc.stdout)
        else:
            # R8 historical ZIP omits tests/compat/: must fail cleanly with --root guidance, not traceback.
            missing_proc = subprocess.run(
                [sys.executable, "-B", str(test_measure_script), str(report_dir)],
                cwd=str(extracted), env=env, capture_output=True, text=True, timeout=30, check=False,
            )
            test_case.assertEqual(missing_proc.returncode, 1, missing_proc.stderr)
            test_case.assertIn("--root", missing_proc.stderr)
            test_case.assertNotIn("Traceback", missing_proc.stderr)
            if alt_compat_root is not None:
                override_proc = subprocess.run(
                    [sys.executable, "-B", str(test_measure_script), str(report_dir),
                     "--root", str(alt_compat_root)],
                    cwd=str(extracted), env=env, capture_output=True, text=True, timeout=30, check=False,
                )
                test_case.assertEqual(override_proc.returncode, 0, override_proc.stderr)
                test_case.assertIn("TEST-051 replay passed, 11 mutations rejected, restored sample passed",
                                   override_proc.stdout)


class R9StageUnitTests(unittest.TestCase):
    def test_r8_unchanged_and_r9_superset(self):
        r8 = pack.source_names(aot_tool=True, stage="R8")
        r9 = pack.source_names(aot_tool=True, stage="R9")
        self.assertTrue(r8 < r9)
        expected_r9_only = {
            "docs/adr/0032-finalization.md",
            "docs/adr/0033-simd-software.md",
            "docs/adr/0034-r9-resources.md",
            "docs/adr/0035-r9-platform-sync.md",
            "docs/contracts/ABI.md",
            "docs/contracts/error-codes.md",
            "docs/design/037-r9-platform-sync.md",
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
            "tests/kernel/targets/verify_wasm_simd.py",
            "tests/kernel/targets/wasm_simd_test.cpp",
            "tests/kernel/cost/matrix.py",
            "tests/kernel/cost/matrix_x64_aot.cpp",
            "tests/kernel/cost/matrix_x64_r9.c",
            "tests/kernel/cost/matrix_wasm.c",
            "tests/kernel/cost/matrix_wasm_static.cpp",
            "tests/kernel/cost/matrix_wasm_runner.cjs",
            "tests/kernel/cost/test_matrix.py",
            "tests/kernel/release/wasm_consumer.c",
            "tests/kernel/release/wasm_consumer.js",
            *pack.WAVE14_COMPAT_SOURCES,
        }
        for path in expected_r9_only:
            self.assertNotIn(path, r8, f"R8 layout must stay unchanged: {path}")
            self.assertIn(path, r9, f"R9 layout missing required source: {path}")
        self.assertEqual(r9 - r8, expected_r9_only)
        self.assertFalse(any(p.startswith("tests/kernel/surface/") for p in r9),
                         "tests/kernel/surface/ must stay repo-only")
        for path in r9:
            self.assertTrue((pack.ROOT / path).is_file(), f"Missing R9 source on disk: {path}")
        for path in ("docs/adr/0035-r9-platform-sync.md",
                     "docs/design/037-r9-platform-sync.md",
                     "tests/kernel/targets/verify_wasm_simd.py",
                     "tests/kernel/targets/wasm_simd_test.cpp"):
            self.assertEqual(product.disposition("sources/" + path), "LOCAL_FIXTURE", path)
        for path in pack.WAVE14_COMPAT_SOURCES:
            expected_treatment = (
                "LOCAL_FIXTURE" if path.startswith("tests/") else "INTERNAL_IMPLEMENTATION"
            )
            self.assertEqual(product.disposition("sources/" + path), expected_treatment, path)

    def test_r9_roundtrip_and_negative_controls(self):
        r9_files = _synthetic_package("R9", aot_tool=True)
        r9_raw = pack.encode(r9_files)
        r9_sha = pack.digest(r9_raw)
        verified = pack.verify(r9_raw, "R9", r9_sha)
        self.assertEqual(set(verified), set(r9_files))
        self.assertIn(b"NCR_ApiR9::seal_profile", verified["README.md"])
        self.assertIn(b"ADR-0033", verified["README.md"])
        self.assertIn(b"ADR-0034", verified["README.md"])
        self.assertIn(b"ADR-0035", verified["README.md"])
        self.assertIn(b"cost/matrix.py", verified["README.md"])
        self.assertIn(b"verify_wasm_simd.py", verified["README.md"])
        self.assertIn(b"wasm_consumer.c", verified["README.md"])
        self.assertIn(b"wasm_consumer.js", verified["README.md"])
        self.assertNotIn(b"wasm_consumer.{c,js}", verified["README.md"])
        self.assertNotIn(b"NCR_ApiR9::seal_profile", pack.instructions("R8", True))
        self.assertNotIn(b"ADR-0033", pack.instructions("R8", True))
        self.assertNotIn(b"ADR-0034", pack.instructions("R8", True))
        self.assertNotIn(b"ADR-0035", pack.instructions("R8", True))

        # Cross-stage rejection: R9 archive must fail R8 verify and vice versa.
        with self.assertRaisesRegex(ValueError, "ZIP inventory"):
            pack.verify(r9_raw, "R8", r9_sha)
        r8_raw = pack.encode(_synthetic_package("R8", aot_tool=True))
        with self.assertRaisesRegex(ValueError, "ZIP inventory"):
            pack.verify(r8_raw, "R9", pack.digest(r8_raw))

        # Dropping any Wave 8/10/11/13/14/15 standalone fixture or R9 ADR/DESIGN must fail R9 validation.
        for path in ("docs/adr/0033-simd-software.md",
                     "docs/adr/0034-r9-resources.md",
                     "docs/adr/0035-r9-platform-sync.md",
                     "docs/design/037-r9-platform-sync.md",
                     "tests/kernel/profile/consumer.c", "tests/kernel/compat/r9_consumer.c",
                     "tests/kernel/targets/verify_profile_wasm.py",
                     "tests/kernel/targets/values_unsupported.c",
                     "tests/kernel/targets/verify_values_wasm.py",
                     "tests/kernel/targets/verify_wasm_ctests.py",
                     "tests/kernel/targets/verify_wasm_simd.py",
                     "tests/kernel/targets/wasm_simd_test.cpp",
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
                     "tests/kernel/release/wasm_consumer.js",
                     "tests/compat/coverage/protected.json",
                     "tests/compat/il/win-x64-10.0.14.json",
                     "tests/compat/surface/summary.json",
                     "tools/compat/bcl_audit/paths.py",
                     "tools/compat/il/Inventory.cs",
                     "tools/compat/surface/run.py"):
            with self.subTest(missing=path):
                damaged = r9_files.copy()
                del damaged["sources/" + path]
                damaged[f"R9-{pack.FULL}"] = pack.manifest(damaged, "sources/")
                damaged[pack.FULL] = pack.manifest(damaged)
                with self.assertRaisesRegex(ValueError, "package inventory"):
                    pack.validate(damaged, "R9")

    def test_standalone_extracted_zip_replay(self):
        # Build real-source R9 and R8 archives, extract completely outside the repository,
        # and verify collect.py/upstream.py imports, test_measure.py execution, and ref_fields.ps1.
        r9_raw = pack.encode(_synthetic_package("R9", aot_tool=True, real_sources=True))
        r9_files = pack.verify(r9_raw, "R9", pack.digest(r9_raw))
        _verify_standalone_extracted_zip(self, r9_files, "R9")

        r8_raw = pack.encode(_synthetic_package("R8", aot_tool=True, real_sources=True))
        r8_files = pack.verify(r8_raw, "R8", pack.digest(r8_raw))
        with tempfile.TemporaryDirectory(prefix="novaclr-r9-compat-root-") as r9_tmp:
            r9_dir = Path(r9_tmp) / "r9"
            pack.extract(r9_files, r9_dir)
            _verify_standalone_extracted_zip(self, r8_files, "R8", alt_compat_root=r9_dir / "sources")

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
