"""Pack an unpublished Windows x64 development SDK from two MSVC installs.

python -B tests/kernel/release/pack.py --stage R9 --debug D --release R --out NEW.zip
python -B tests/kernel/release/pack.py --stage R9 --verify NEW.zip --sha256 HEX --extract NEW
(--stage R8 remains supported for historical R8 package layouts.)
For an R6+ extended SDK built with NOVACLR_BUILD_AOT_TOOL=ON append --aot-tool.

Use the checker for the same source revision. Supply an independently recorded
ZIP digest before trusting an archive. Manifest consistency does not prove origin.
"""
import argparse
import hashlib
import io
from pathlib import Path, PureWindowsPath
import re
import sys
from zipfile import BadZipFile, ZIP_DEFLATED, ZipFile, ZipInfo

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
from dependencies import audit, rules  # noqa: E402


# Only named fixtures accompany the build graph. The frozen r0 header is a
# relinking control, never an installed header or a legacy implementation.
EXTRAS = {
    "reference": "Observations.cs verify.ps1",
    "compat": "r0/novaclr/api.h r1_consumer.c r3_consumer.c r6_consumer.c relink.py verify.py",
    "aot": ("consumer.cpp generate_segments.cpp Oracle.cs segments_test.cpp standalone_test.cpp "
            "Variation.cs verify_package.ps1 verify_segments.ps1 verify.ps1"),
    "mixed": ("consumer.cpp fixture.h generate.cpp managed_consumer.cpp managed_fixture.h "
              "managed_generate.cpp ReferenceReturn.cs verify.ps1"),
    "static": "host.c observe.cpp retry.cpp verify.ps1 Versioned.cs",
    "scalar": "Absent.cs Choices.cs Oracle.cs run.ps1 scalar.c",
    "calls": "calls.c Calls.cs Forward.cs Oracle.cs Provider.cs run.ps1",
    "types": ("binding_test.cpp dispatch_test.cpp DispatchCases.cs forwarders.ps1 instances.ps1 run.ps1 "
              "assignability_test.cpp dispatch_plan_test.cpp DispatchEntry.cs relations_fixture.cs "
              "dispatch_inputs.ps1 verify_closure.ps1 StaticCases.cs static_dispatch_test.cpp "
              "DelegateTargets.cs delegate_target_test.cpp delegate_targets.ps1 Reflect.cs runtime_type_test.cpp"),
    "vm": ("verify_eh.ps1 exception_driver_test.cpp exception_reference.ps1 CrossFrame.cs "
           "ExceptionReference.cs initializer_driver_test.cpp initializer_reference.ps1 "
           "InitializerCases.cs InitializerReference.cs literal_pool_test.cpp literal_reference.ps1 "
           "LiteralCases.cs LiteralReference.cs managed_move_test.cpp SpanReturns.cs "
           "VolatileFields.cs volatile_fields_test.cpp static_borrow_test.cpp"),
    "pal": "WindowsLocale.cs verify_windows_locale.ps1",
    "boxing": "Places.cs",
    "vm/transfer": "run.ps1 Transfer.cs Reference.cs Assignment.cs",
    "ir": ("proof_test.cpp ProofCases.cs CalliCases.cs managed_calli_host.c managed_calli_test.cpp "
           "verify_calli.ps1"),
    "delegate": "Cases.cs Cross.cs Reference.cs run.ps1",
    "bcl": ("EmptyCases.cs StringCases.cs TypeCases.cs string_fields_test.cpp type_queries_test.cpp "
            "alignment_projection_test.cpp array_view_test.cpp fill_path_test.cpp pinned_move_test.cpp "
            "copy_path_test.cpp ArrayProbe.cs ArrayQueryCases.cs ConfigurationCases.cs "
            "ExplicitInitialization.cs MonitorCases.cs array_type_query_test.cpp assignment_test.cpp "
            "class_constructor_test.cpp configuration_facts_test.cpp configuration_reference.ps1 "
            "monitor_il_test.cpp resource_access_test.cpp"),
    "collections": "CollectionCases.cs Reference.cs collection_trace.cpp run.ps1",
    "fill": ("FillCases.cs Oracle.cs trace.cpp run.ps1 README.txt "
             "Capability.cs CapabilityReference.cs verify_capabilities.ps1"),
    "metadata": "ResourceReference.cs manifest_resource_test.cpp resource_reference.ps1",
    "triage": "probe.cpp",
    "termination": "termination_test.cpp Termination.cs verify_termination.ps1",
    "thread_static": "thread_static_test.cpp ThreadStorage.cs ThreadReference.cs verify_thread_static.ps1",
    "gc": "pressure_test.cpp",
    "il": "framework_facts_test.cpp",
    "framework": "framework.c process.ps1 run.ps1",
    "novel": "novel.c Novel.cs Oracle.cs run.ps1",
    "targets": ("bridge.c consumer.c driver.js framework_target.c generated.c objects.cpp "
                "verify_wasm.py verify_wasm_objects.py"),
    "cost": "host.c Oracle.cs run.py work.cpp",
    "consumer": "CMakeLists.txt main.c",
    "dependencies": "audit.py rules.py",
    "release": "pack.py test_pack.py",
}
# Standalone reference drivers and private tests are not CTest targets.
# Keep this list explicit. Never ship every file found in a test directory.
# Additional sources for the default runtime conformance suites.
CONFORMANCE_EXTRAS = {
    "bcl/refcheck": "Exercises.cs observe.cpp README.txt Reference.cs run.py test_run.py",
    "byref_errors": "Cells.cs observe.cpp Oracle.cs run.py",
    "eh_initialization": "Cases.cs observe.cpp Oracle.cs README.txt verify.ps1",
    "types/native_messages": "Messages.cs Oracle.cs compare.py reference_slot.h run.ps1 signatures.cpp",
    "types/slots": "Cases.cs Oracle.cs OwnerCases.cs owner_map.cpp run.ps1",
    "static/shapes": "client.c Delivery.cs Oracle.cs run.py stress.cpp trace.cpp Warehouse.cs",
    "vm/copy_order": (
        "Copies.cs Proofs.cs Reference.cs run.ps1 transfer_trace.cpp vector_returns_test.cpp "
        "verify_returns.ps1 verify_trace.ps1"),
    "vm/bulk": "batch_audit.h bulk_test.cpp Cases.cs Oracle.cs run.ps1",
    "arguments": "Inventory.cs Ledger.cs Oracle.cs README.txt run.py",
    "bcl": (
        "ArrayLengthReference.cs InlineCases.cs inline_projection.ps1 inline_projection_test.cpp "
        "verify_array_length.ps1 "
        "array_identity.ps1 array_identity_test.cpp ArrayIdentityCases.cs "
        "RefFields.cs RefFieldsReference.cs ref_fields.ps1 "
        "NullableBorrows.cs NullableBorrowsReference.cs null_borrows_test.cpp "
        "TwinFields.cs TwinUse.cs "
        "enum_data_test.cpp enum_data.ps1 EnumCases.cs "
        "ByteClearCases.cs byte_clear.ps1 byte_clear_test.cpp "
        "borrow_queries.ps1 BorrowQueries.cs BorrowReference.cs RequiredAtomics.cs "
        "RequiredAtomicsReference.cs resource_identity.ps1 ResourceCases.cs "
        "ResourceOracle.cs string_construction_test.cpp StringConstructionCases.cs "
        "verify_identity_registration.ps1 verify_required.ps1 "
        "verify_string_construction.ps1 zero_window.ps1 zero_window_test.cpp "
        "ZeroWindowCases.cs"),
    "coverage/csharp": (
        "features.txt host.c observe.py observe_manifest.py Oracle.cs README.txt "
        "reference.py test_matrix.py test_transition.py transition.py triage.ps1"),
    "delegate_order": "Calls.cs Direct.cs direct.py order.cpp Reference.cs Signals.cs verify.ps1",
    "culture_cases": "Cases.cs Labels.cs MakeResources.cs Oracle.cs README.txt run.py test_observer.py ThreadCases.cs",
    "error_behavior": "Cases.cs fault_reference.py Oracle.cs README.txt run.py test_observer.py",
    "call_initialization": "Inputs.cs observe.cpp Oracle.cs verify.ps1",
    "gc": "verify_deferred.ps1",
    "gc/reference": "README.md WaitCases.cs WaitCases.ps1 WeakReferenceCases.cs",
    "types/pinned_count": "Pinned.cs Reference.cs probe.cpp verify.ps1",
    "types/borrow_fields": "Borrowed.cs check.cpp Observe.cs",
    "il": (
        "instance_writes.py InstanceWrites.cs InterfaceWrites.cs LocalWrites.cs ReceiverWrites.cs "
        "virtual/Cases.cs virtual/Contracts.cs virtual/Oracle.cs virtual/host.c virtual/run.ps1 "
        "write_application.cpp write_application.ps1 "
        "WriteConsumer.cs WriteOracle.cs WriteSupplier.cs"),
    "ir": (
        "borrow_calls_test.cpp BorrowCases.cs BorrowLinks.cs BorrowOracle.cs "
        "verify_borrow.ps1"),
    "r5": ("extensions.py extensions.txt installed.py joint.py observe.py pair.py README.txt "
           "tail.py test_evidence.py test_installed.py"),
    "types/boxed_join": "Boxes.cs Reference.cs probe.cpp verify.ps1",
    "message_effects": "Oracle.cs Probe.cs README.txt run.py",
    "static": "proof.cpp",
    "targets": "target_layout.cpp verify_target_layout.py verify_wasm_graph.py WidthFixture.cs",
    "types": (
        "instance_shape_test.cpp ShapeCases.cs ShapeOracle.cs verify_shape.ps1 "
        "EmptyHierarchy.cs EmptyReference.cs InitConsumer.cs InitContracts.cs InitOracle.cs "
        "empty_layout_test.cpp instance_init_test.cpp verify_instance_init.ps1 "
        "ReentryCases.cs ReentryOracle.cs reentry_test.cpp verify_reentry.ps1 "
        "countdown_test.cpp CountdownOracle.cs Countdowns.cs IdentityInputs.cs "
        "IdentityOracle.cs IdentityShapes.cs Inherited.cs InheritedReference.cs "
        "recursive_host.c RecursiveCases.cs RecursiveContracts.cs RecursiveOracle.cs "
        "SequentialHierarchy.cs SequentialObservation.cs type_identity_test.cpp "
        "verify_countdown.ps1 verify_identity.ps1 verify_inherited.ps1 verify_recursive.ps1 "
        "verify_sequential.ps1"),
    "types/modifiers": (
        "Consumer.cs Inputs.cs Library.cs Reference.cs replay.py run.ps1 Shadow.cs "
        "signature_test.cpp"),
    "types/readonly_signatures": "Contracts.cs declarations.cpp Fields.cs Reference.cs run.ps1 Single.cs",
    "vm": (
        "exception_writes.ps1 exception_writes_test.cpp ExceptionWrites.cs "
        "ExceptionWritesReference.cs verify_exception_writes.ps1"),
    "vm/lifetime": "lifetime_test.cpp Oracle.cs Ownership.cs run.ps1",
}

R8_EXTRAS = {
    "sdk": "CMakeLists.txt check.c main.cpp verify_consumer.ps1",
    "bcl": ("IdentityCases.cs object_hash_test.cpp span_views_test.cpp "
            "BitCastCases.cs FieldSpanCases.cs MemoryCases.cs bit_cast_test.cpp "
            "field_span_test.cpp memory_il_test.cpp"),
    "block": "BlockFixtures.cs README.txt run.py",
    "boxing": "BoxEmit.cs Reference.cs lifetime.cpp reference.ps1 run.ps1",
    "boxing/nullable": "BareEmit.cs Methods.cs Mimic.cs Options.cs lifetime.cpp reference.ps1 run.ps1",
    "coverage/il": ("Catalog.cs ManagedFixtures.cs README.txt bodies.py managed.cpp managed.py "
                    "FrameWindows.cs frame_windows.cpp frame_windows.ps1 "
                    "measure.py probe.cpp test_managed.py test_measure.py"),
    "framework": "FrameworkReference.cs manifest.ps1 manifest.txt manifest_test.cpp run-manifest.ps1",
    "host_values": "Reference.cs Values.cs consumer.c reference.ps1 run.ps1 typed_driver_test.cpp",
    "integers": "EdgeEmit.cs Integers.cs Reference.cs run.ps1",
    "integers/narrow": "NarrowEmit.cs run.ps1",
    "inventory": "Boundaries.cs Reference.cs collect.py expanded.txt package.txt selection.csv upstream.c upstream.py",
    "numeric": "Numbers.cs Oracle.cs TanhOracle.cs consumer.c run.ps1 tanh.cpp tanh.ps1 trace.cpp",
    "tail": "README.txt TailFixtures.cs frame_cases.py run.py tail.cpp",
    "targets": "wasm_static.cpp callback/reference.c",
    "typed": ("CompileErrors.cs DynamicHandles.cs Reference.cs TypedCases.cs VarargFloor.cs "
              "arg_iterator_test.cpp argument_frames_test.cpp binding_test.cpp dynamic_handles_test.cpp "
              "frame_borrow_test.cpp run.ps1 typed_host.c verify_handles.ps1"),
    "types": "ConstraintImage.cs VectorLayout.cs constraint_image.c vector_layout_test.cpp verify_constraint.ps1",
    "value_binding": "Entry.cs check.cpp run.ps1",
    "variance": "Cases.cs Reference.cs check.cpp run.ps1",
    "vm": ("CloneCases.cs CloneReference.cs clone_test.cpp verify_clone.ps1 "
           "nullable_pressure_test.cpp"),
}
R9_DOCS = (
    "docs/adr/0032-finalization.md",
    "docs/adr/0033-simd-software.md",
    "docs/adr/0034-r9-resources.md",
    "docs/adr/0035-r9-platform-sync.md",
    "docs/contracts/ABI.md",
    "docs/contracts/error-codes.md",
    "docs/design/037-r9-platform-sync.md",
)
R9_EXTRAS = {
    "compat": "r8_consumer.c r9_consumer.c",
    "profile": "consumer.c",
    "runtime": "CwtLifetimeCases.cs verify_cwt_lifetime.ps1",
    "static": "borrows_mixed.cpp verify_borrows.ps1",
    "targets": "profile_unsupported.c verify_profile_wasm.py",
}
# Wave 10 Stage 10.1B standalone Wasm32 verification fixtures included in R9+.
WAVE10_EXTRAS = {
    "targets": "values_unsupported.c verify_values_wasm.py verify_wasm_ctests.py",
}
# Wave 11 Stage 11.1B standalone cross-target benchmark matrix and Wasm32 SDK
# consumer fixtures included in R9+.
WAVE11_EXTRAS = {
    "cost": ("matrix.py matrix_x64_aot.cpp matrix_x64_r9.c matrix_wasm.c "
             "matrix_wasm_static.cpp matrix_wasm_runner.cjs test_matrix.py"),
    "release": "wasm_consumer.c wasm_consumer.js",
}
# Wave 14 Stage 14.1A standalone Wasm32 pure-software SIMD/Numerics parity
# verification fixtures included in R9+.
WAVE14_EXTRAS = {
    "targets": "verify_wasm_simd.py wasm_simd_test.cpp",
}
# Wave 14 Stage 14.1A pinned read-only compat support files for standalone
# extracted-ZIP replay of inventory/{collect,upstream}.py and
# coverage/il/{measure,test_measure}.py.
WAVE14_COMPAT_SOURCES = (
    "tests/compat/coverage/protected.json",
    "tests/compat/il/win-x64-10.0.14.json",
    "tests/compat/surface/summary.json",
    "tools/compat/bcl_audit/baseline.py",
    "tools/compat/bcl_audit/paths.py",
    "tools/compat/coverage/Protected.cs",
    "tools/compat/coverage/assign.py",
    "tools/compat/coverage/compare_runs.py",
    "tools/compat/coverage/owners.py",
    "tools/compat/coverage/protected.py",
    "tools/compat/coverage/review.py",
    "tools/compat/il/Inventory.cs",
    "tools/compat/il/Program.cs",
    "tools/compat/surface/Program.cs",
    "tools/compat/surface/Signatures.cs",
    "tools/compat/surface/Surface.csproj",
    "tools/compat/surface/run.py",
)
COPIES = {
    "LICENSE": "LICENSE",
    "THIRD_PARTY_NOTICES.txt": "THIRD_PARTY_NOTICES.txt",
    "consumer/CMakeLists.txt": "tests/kernel/consumer/CMakeLists.txt",
    "consumer/main.c": "tests/kernel/consumer/main.c",
}
CRT = {"Debug": b"MDd_DynamicDebug", "Release": b"MD_DynamicRelease"}
PACKAGE = "lib/cmake/NovaCLR"
FULL = "SHA256SUMS.txt"
# The R3 package predates the additional EH and transfer fixtures. Pin the
# complete sorted member list independently of its two content manifests.
R3_INVENTORY = "111ff878c8a2ffed0f1ef5af9a5fae8485c2e29d5f8ee0827caa3570588eb50e"
R4_INVENTORY = "27e2c548cb59a586246a25195d470fb670d602bdb70438fb039eed6b3eeff7d8"
R5_INVENTORY = "be780cf973396de0e541a54248d887e25856123562c5991da49e38552001e01d"
R5_THREAD_STATIC = "9d39d1eefc59d161ece8596bafbff9789007ed2733bf13c500b00abb1407886b"
R6_INVENTORY = "e08d108b18c35e49637a77e76a61d080be7afd763afc60e76911e73b6ae25e19"
R6_EXTENDED = "dbaa29b0c0b7a8353c23dd5e09062bdc1048629270bb24df4f194606ce1e290f"
R6_THREAD_STATIC = "62bd0845719e380481feca310db791b8def5adf2ecb73979cf994b67ec350b91"
R6_THREAD_STATIC_EXTENDED = "c0076a2cbf4585f49a842326283b844b0cf2031b1a12e708c805ab3b221a2a54"
# Exact R7 inventories for the core-only and extended forms, respectively.
# The suffix files are part of each digest, including the stage manifest.
R7_INVENTORIES = {
    False: {
        "913742e9a5d73bcdbf442b74911dc3bcd88d24a57cae1c58470769c401e16003",
        "8e596ebe2afa95f2b606e6cee97c46e0eec646b6b4d400c3100967801b6add24",
        "fc1be8cdba62ec0c4ee9e0809041841f5f06bb190ec370f711ee96ed9f0ff15b",
        "eee99a1c58daff4c718f0ff074f4a3930c46758747af0fb7bcfcf35f477c206a",
        "c586031769681b802d6576a9e22da3d66482545f5f2348966d5754fa7bbd1c77",
    },
    True: {
        "a94c388b1fff52d2df94b15909a822290e4542804a602d93fda5f58d0c632a7c",
        "65b957fad27e46a300308cefc378ebdd5e814b24f6633f5fc0e9b2c677d1d4e8",
        "0a02c415301a2187f2a1648b0f187be24705010cbdf42a78d6baefcc86266af2",
        "51824a93a501c61d48ee7daa9666610aef5a9a70d48960e33fd9ee51bf5ffa25",
        "849993f53ed58cc5f7c625b8b11c02790696c2a6210a507f9241a29e107fe795",
    },
}
THREAD_STATIC = "src/vm/thread_identity.h" in rules.production_files()
DEBUG_TARGET = (rb'INTERFACE_COMPILE_DEFINITIONS '
                rb'"\$<\$<AND:\$<CONFIG:Debug>,\$<COMPILE_LANGUAGE:CXX>>:_ITERATOR_DEBUG_LEVEL=0>"')
TOOL = "bin/ncr_aot.exe"
PRIVATE = ("share/novaclr/aot/mixed.h", "share/novaclr/aot/static_package.h")


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def source_names(aot_tool=False, stage=None):
    files = {"CMakeLists.txt", "cmake/NovaCLRConfig.cmake", "cmake/msvc_dependencies.py",
             "LICENSE", "THIRD_PARTY_NOTICES.txt", "tests/kernel/verify_install.py",
             "tests/kernel/verify_r5.ps1", "tests/kernel/vm/exception_public.c",
             "docs/examples/kernel/KernelCases.cs", "docs/examples/kernel/Reference.cs",
             "docs/examples/kernel/reference.ps1", "docs/examples/Probe/Probe.csproj",
             "docs/examples/Probe/Program.cs", *rules.production_files(aot_tool=True),
             "src/aot/verified_batch.cpp", "src/aot/verified_batch.h", "tools/aot/kernel/compile.cpp"}
    if THREAD_STATIC:
        files.update("tests/kernel/thread_static/" + name for name in
                     ("thread_static_test.cpp", "ThreadStorage.cs", "ThreadReference.cs", "verify_thread_static.ps1"))
    if stage and int(stage[1:]) >= 7:
        files.add("docs/examples/kernel/timer.c")
        files.update("tests/kernel/drain/" + name for name in
                     ("drain.c", "Fault.cs", "legacy.c", "verify.ps1"))
        files.update("tests/kernel/threading/" + name for name in
                     ("cooperative_initializer_test.cpp", "verify_cooperative_aot.ps1",
                      "timer_unsupported.c", "verify_timer_wasm.py"))
    if stage and int(stage[1:]) >= 8:
        files.update(("docs/adr/0027-host-values.md", "docs/contracts/host-values.md"))
        files.update(("src/types/type_identity.h", "docs/examples/kernel/values.c",
                      "docs/examples/kernel/ValueCells.cs", "docs/examples/kernel/values.ps1",
                      "docs/examples/kernel/values.md"))
        for folder, names in CONFORMANCE_EXTRAS.items():
            files.update(f"tests/kernel/{folder}/{name}" for name in names.split())
        for folder, names in R8_EXTRAS.items():
            files.update(f"tests/kernel/{folder}/{name}" for name in names.split())
    if stage and int(stage[1:]) >= 9:
        files.update(R9_DOCS)
        files.update(WAVE14_COMPAT_SOURCES)
        for extras in (R9_EXTRAS, WAVE10_EXTRAS, WAVE11_EXTRAS, WAVE14_EXTRAS):
            for folder, names in extras.items():
                files.update(f"tests/kernel/{folder}/{name}" for name in names.split())
    for tests in (rules.TESTS, rules.DLL_TESTS, rules.FRAMEWORK_TESTS, getattr(rules, "CALLS_TESTS", {})):
        files.update("tests/kernel/" + name for name in tests.values())
    for folder, names in EXTRAS.items():
        files.update(f"tests/kernel/{folder}/{name}" for name in names.split())
    return files


def installed(config, aot_tool=False):
    return (rules.PUBLIC, "lib/novaclr.lib", f"{PACKAGE}/NovaCLRConfig.cmake",
            f"{PACKAGE}/NovaCLRTargets.cmake", f"{PACKAGE}/NovaCLRTargets-{config.lower()}.cmake"
            ) + ((TOOL, *PRIVATE) if aot_tool else ())


def extended(existing):
    return any(f"{config}/{TOOL}" in existing for config in CRT)


def names(stage, existing=(), aot_tool=False):
    require(re.fullmatch(r"R(?:[3-9]|[1-9][0-9]+)", stage), "expected R3 or later")
    aot_tool = aot_tool or extended(existing)
    require(not aot_tool or int(stage[1:]) >= 6, "extended SDK requires R6 or later")
    historic = {"R7": R7_INVENTORIES[aot_tool],
                "R3": {R3_INVENTORY}, "R4": {R4_INVENTORY},
                "R5": {R5_INVENTORY, R5_THREAD_STATIC},
                "R6": {R6_EXTENDED, R6_THREAD_STATIC_EXTENDED} if aot_tool else
                      {R6_INVENTORY, R6_THREAD_STATIC}}
    historic["R5"].add("f68e233be737f19779bc9a429c58468972acf0d464ef645e1b55ed9fbf9aa1bd")
    historic["R6"].add("283fd10b18fbdcf5b5a85f88aac0ea0d3cef12e14a239ad585b86fa419795ddc" if aot_tool
                       else "fa6feb586a6d542532c9799625973160a458614656db2e65b2537a9c6f71ae88")
    historic["R5"].add("d2b286a542b16aa6f972749c5c11f3b8f9fd3d7de333f22119d46e89916abbeb")
    historic["R6"].add("02f1159390aaa439738f51460fd554f43cb043f40d3052be34fa183faf90c63d" if aot_tool
                       else "963a96a2ea91faf67f2a914e766419a51d999f809c046509c47e5c556f1ad25e")
    historic["R5"].add("1c7cb2a5b130baaf95f3608f839aa53b983d7ee6a39be29df0b4eeffef60e5fd")
    historic["R6"].add("e0c0785a9b1ce146f3ee8e873350f54045cebf3b36feff2655c2894290298dbd" if aot_tool
                       else "657c88d392a560c84721d641ee07e402539f4844c1afd14718eb8637feb6658b")
    historic["R5"].add("245e7e26de70c87cdf2e471296b873c50b1a4ff206008b2b5cd3349981aa56a4")
    if (stage in historic and all("\n" not in path for path in existing)
            and digest("\n".join(sorted(existing)).encode()) in historic[stage]):
        return set(existing)
    require(stage not in historic, "package inventory mismatch (historical ZIP inventory)")
    files = {f"sources/{name}" for name in source_names(aot_tool, stage)}
    files.update(f"{config}/{name}" for config in CRT for name in installed(config, aot_tool))
    files.update((*COPIES, "README.md", f"{stage}-{FULL}", FULL))
    require(len(files) == len({p.casefold() for p in files}), "ambiguous Windows path")
    for path in files:
        require(re.fullmatch(r"[a-zA-Z0-9_./-]+", path) and
                all(p and not p.endswith(".") and not PureWindowsPath(p).is_reserved()
                    for p in path.split("/")), f"invalid relative path {path}")
    return files


def instructions(stage, aot_tool):
    thread_static = """
    & ./sources/tests/kernel/thread_static/verify_thread_static.ps1 @common -OutDir "$work/thread-static-$cfg"
""" if THREAD_STATIC else ""
    timers = int(stage[1:]) >= 7
    runtime_note = """
For direct MSVC C++ links to Debug, compile all C++ objects, including generated
package code, with /MDd /D_ITERATOR_DEBUG_LEVEL=0. The exported CMake target
sets this for Debug C++ consumers. C11 consumers use /MDd without the C++ macro.
Use /MD for Release. Include bcrypt.lib when linking the static archive directly.
""" if timers else ""
    calls = """
& ./sources/tests/kernel/calls/run.ps1 -Prefix "$sdk/Release" -Configuration Release -Dotnet $dn -Cases $cases -Probe "$work/fixtures/Probe.dll" -OutDir "$work/calls"
""" if timers else ""
    calls_arg = ' --calls "$work/calls/Calls.dll"' if timers else ""
    drain = """
    $legacy = @{}
    if (Test-Path variable:r6Root) { $legacy.LegacyPrefix = "$r6Root/$cfg" }
    & ./sources/tests/kernel/drain/verify.ps1 -Prefix "$sdk/$cfg" -Configuration $cfg -Dotnet $dn -Cases $cases -OutDir "$work/drain-$cfg" @legacy
""" if timers else ""
    offline = """
    & ./sources/tests/kernel/aot/verify_package.ps1 -Prefix "$sdk/$cfg" -Configuration $cfg -Dotnet $dn -Cases $cases -OutDir "$work/package-$cfg"
    & ./sources/tests/kernel/static/verify.ps1 -Prefix "$sdk/$cfg" -Configuration $cfg -Dotnet $dn -Cases $cases -OutDir "$work/static-$cfg"
    & ./sources/tests/kernel/mixed/verify.ps1 -Library "$sdk/$cfg/lib/novaclr.lib" -Configuration $cfg -Dotnet $dn -Cases $cases -Fill -OutDir "$work/mixed-$cfg"
    """.strip() if aot_tool else ""
    if timers and aot_tool:
        offline += """
    & ./sources/tests/kernel/threading/verify_cooperative_aot.ps1 -BuildDir "$work/rebuild/$cfg" -Config $cfg -Cases $cases -Framework $fx -OutDir "$work/cooperative-$cfg"
"""
    legacy_note = """
For the R6 and R7 object relink checks, set $r6Root to the separately verified
R6 SDK root before running this block. The drain driver passes -LegacyPrefix
for each matching configuration and links the same two C11 objects to both
libraries. Without $r6Root it checks only the current SDK. The timer test uses
a Windows producer and owner-driven managed calls. It does not test .NET Task
scheduling. The separate threading/verify_timer_wasm.py driver expects a Wasm
installation and tests refusal on that target.
""" if timers else ""
    extra = """
The optional offline generator lives in bin/ncr_aot.exe under each configuration.
Run Release/bin/ncr_aot.exe --help. Its generated C++ requires the matching
share/novaclr/aot headers. Those files and sources/src are private, same-build
contracts. Never add them to the public include path or export the generator
as a runtime dependency. Use -DNOVACLR_BUILD_AOT_TOOL=ON for a CMake rebuild.
""" if aot_tool else ""
    values = """
& ./sources/tests/kernel/sdk/verify_consumer.ps1 -DebugPrefix "$sdk/Debug" -ReleasePrefix "$sdk/Release" -OutDir "$work/sdk-consumer"
& ./sources/tests/kernel/host_values/reference.ps1 -Dotnet $dn -OutDir "$work/values-ref"
foreach ($cfg in 'Debug','Release') {
    & ./sources/tests/kernel/host_values/run.ps1 -Prefix "$sdk/$cfg" -Configuration $cfg -Framework $fx -Reference "$work/values-ref" -OutDir "$work/values-$cfg"
}
""" if int(stage[1:]) >= 8 else ""
    profile_note = """
The R9 table tail adds NCR_ApiR9::seal_profile for explicitly profiled domains
(Phase C1 RuntimeLifetime, Phase C2 controlled PlatformEventTracing,
ADR-0034 opt-in Win-x64 read-only in-memory PE embedded manifest resources, and
ADR-0035 opt-in Win-x64 R9 C2 single-owner Lock + sealed virtualized environment
and processor services).
Default R0-R8 seal, R6 seal_static, and Wasm32 seal_profile remain closed for
profiled lifetime/tracing/resource/sync services; ADR-0033 deterministic pure-software
Vector64/Vector128 and System.Numerics semantics apply uniformly across targets.
Verify the pure-C11 profile consumer in sources/tests/kernel/profile/consumer.c,
R8/R9 relink via sources/tests/kernel/compat/relink.py (--r8 / --r9), R6 borrow
packages via sources/tests/kernel/static/verify_borrows.ps1, CWT lifetime via
sources/tests/kernel/runtime/verify_cwt_lifetime.ps1, cross-target benchmark
matrix via sources/tests/kernel/cost/matrix.py, Wasm32 release SDK consumer
via sources/tests/kernel/release/wasm_consumer.c and
sources/tests/kernel/release/wasm_consumer.js, and Wasm32 verification
via sources/tests/kernel/targets/verify_profile_wasm.py,
sources/tests/kernel/targets/verify_values_wasm.py,
sources/tests/kernel/targets/verify_wasm_ctests.py, and
sources/tests/kernel/targets/verify_wasm_simd.py.
""" if int(stage[1:]) >= 9 else ""
    return f"""# NovaCLR {stage} local development SDK for Windows x64 MSVC

Unpublished local snapshot. Static .lib files may contain build-machine paths.
Keep private. The stage labels the input, without certifying stage acceptance.
Microsoft binaries and third-party toolchains are external. Use only trusted inputs.
{extra}

Record the ZIP SHA-256 printed at creation separately. Check it with Get-FileHash
before extracting or running any code. From a trusted matching source tree use
`python -B tests/kernel/release/pack.py --stage {stage} --verify FILE.zip --sha256 HEX --extract NEW`.
{stage}-{FULL} covers all files relative to sources/. {FULL} covers all
entries relative to the ZIP root except itself. Neither manifest authenticates the ZIP.

Run from the extracted root in a fresh x64 MSVC PowerShell 7 developer shell
with Python 3.11+, Ninja, CMake 3.20+, .NET SDK 10.0.403 and win-x64 runtime
10.0.14 on PATH. Stop on failure. Select matching Debug (/MDd) or Release (/MD).
{runtime_note}{legacy_note}{profile_note}

```powershell
$sdk = $PWD.Path
$work = (New-Item -ItemType Directory (Join-Path $env:TEMP ([guid]::NewGuid()))).FullName
foreach ($cfg in 'Debug','Release') {{
    cmake -S consumer -B "$work/$cfg" -G Ninja "-DCMAKE_BUILD_TYPE=$cfg" -DCMAKE_C_COMPILER=cl "-DCMAKE_PREFIX_PATH=$sdk/$cfg"
    cmake --build "$work/$cfg"
    ctest --test-dir "$work/$cfg" --no-tests=error --output-on-failure
}}
$dn = (Get-Command dotnet.exe).Source
$fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
& ./sources/tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$work/fixtures"
$cases = "$work/fixtures/original/KernelCases.dll"
{calls}{values}
python -B sources/tests/kernel/verify_install.py --toolchain msvc --cases "$cases" --probe "$work/fixtures/Probe.dll"{calls_arg} --framework-dir "$fx" --r5-dotnet "$dn" --out "$work/rebuild"{' --aot-tool' if aot_tool else ''}
if ($LASTEXITCODE) {{ throw "Rebuild failed" }}
foreach ($cfg in 'Debug','Release') {{
    {offline}{drain}
    $common = @{{ Prefix = "$sdk/$cfg"; SourceRoot = "$sdk/sources"; Configuration = $cfg; Dotnet = $dn }}
{thread_static}
    & ./sources/tests/kernel/types/verify_closure.ps1 @common -Cases $cases -OutDir "$work/closure-$cfg"
    & ./sources/tests/kernel/types/delegate_targets.ps1 @common -OutDir "$work/targets-$cfg"
    & ./sources/tests/kernel/ir/verify_calli.ps1 -Dotnet $dn -Prefix "$sdk/$cfg" -Config $cfg -OutDir "$work/calli-$cfg"
    & ./sources/tests/kernel/delegate/run.ps1 -Dotnet $dn -Configuration $cfg -OutDir "$work/reference-$cfg"
    & ./sources/tests/kernel/vm/verify_eh.ps1 @common -Cases $cases -OutDir "$work/eh-$cfg"
    & ./sources/tests/kernel/termination/verify_termination.ps1 @common -OutDir "$work/termination-$cfg"
}}
```

Run the following traces individually to see the current execution boundary.
Each script records its own comparison and reports unsupported methods as failures.
Keep those failures when collecting evidence. The termination fixture above is
compiled as a library for the NovaCLR rejection check only.

```powershell
foreach ($cfg in 'Debug','Release') {{
    $common = @{{ Prefix = "$sdk/$cfg"; SourceRoot = "$sdk/sources"; Configuration = $cfg; Dotnet = $dn }}
    & ./sources/tests/kernel/fill/run.ps1 @common -OutDir "$work/fill-$cfg"
    & ./sources/tests/kernel/collections/run.ps1 @common -Cases $cases -OutDir "$work/collections-$cfg"
    & ./sources/tests/kernel/vm/transfer/run.ps1 -Dotnet $dn -Configuration $cfg -Prefix "$sdk/$cfg" -Case All -OutDir "$work/copy-$cfg"
    & ./sources/tests/kernel/vm/transfer/run.ps1 -Dotnet $dn -Configuration $cfg -Prefix "$sdk/$cfg" -Case Assignment -OutDir "$work/assignment-$cfg"
}}
```

The Microsoft process produces independent fixtures and observations. The C11
consumer exercises the bundled library. The separate rebuild audits the sources
and tests both configurations. These checks do not prove binary reproducibility
or full .NET compatibility. The optional compatibility, target and cost tools
require their own external inputs.
""".encode()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def manifest(files, prefix=""):
    return "".join(f"{digest(files[path])}  {path[len(prefix):]}\n"
                   for path in sorted(files) if path.startswith(prefix) and path != FULL).encode()


def validate(files, stage):
    require(set(files) == names(stage, files), "package inventory mismatch")
    require(files[FULL] == manifest(files), "full manifest mismatch")
    require(files[f"{stage}-{FULL}"] == manifest(files, "sources/"), "source manifest mismatch")
    for path, source in COPIES.items():
        require(files[path] == files["sources/" + source], f"copy mismatch {path}")
    for cfg, expected in CRT.items():
        if extended(files):
            exe = files[f"{cfg}/{TOOL}"]
            pe = int.from_bytes(exe[60:64], "little")
            require(exe[:2] == b"MZ" and exe[pe:pe + 6] == b"PE\0\0\x64\x86",
                    f"{cfg} invalid x64 tool")
            for path in PRIVATE:
                require(files[f"{cfg}/{path}"] == files[f"sources/src/aot/{Path(path).name}"],
                        f"{cfg} private header mismatch")
        require(files[f"{cfg}/{rules.PUBLIC}"] == files[f"sources/{rules.PUBLIC}"],
                f"{cfg} header mismatch")
        lib = files[f"{cfg}/lib/novaclr.lib"]
        require(lib.startswith(b"!<arch>\n") and
                set(re.findall(rb"RuntimeLibrary=([A-Za-z_]+)", lib)) == {expected},
                f"{cfg} library or CRT mismatch")
        package = f"{cfg}/{PACKAGE}"
        require(files[f"{package}/NovaCLRConfig.cmake"] == files["sources/cmake/NovaCLRConfig.cmake"],
                f"{cfg} configuration mismatch")
        fragment = files[f"{package}/NovaCLRTargets-{cfg.lower()}.cmake"].decode()
        location = 'IMPORTED_LOCATION_' + cfg.upper() + ' "${_IMPORT_PREFIX}/lib/novaclr.lib"'
        require(location in fragment, f"{cfg} import location mismatch")
        for path in installed(cfg):
            if path.endswith(".cmake"):
                contents = files[f"{cfg}/{path}"]
                if int(stage[1:]) >= 7 and path == f"{PACKAGE}/NovaCLRTargets.cmake":
                    # In this public generator expression AND:\$ is not a drive.
                    contents = contents.replace(rb"\$<AND:\$<CONFIG:Debug>", b"")
                require(not re.search(rb"[a-zA-Z]:[\\/]|\\\\", contents),
                        f"absolute path in {cfg}/{path}")
        if int(stage[1:]) >= 7:
            if cfg == "Debug":
                require(set(re.findall(rb"_ITERATOR_DEBUG_LEVEL=([0-9]+)", lib)) == {b"0"},
                        "Debug iterator ABI mismatch")
            export = files[f"{package}/NovaCLRTargets.cmake"]
            require(DEBUG_TARGET in export,
                    f"{cfg} missing Debug C++ iterator setting")


def collect(stage, prefixes, aot_tool=False):
    require(stage in ("R8", "R9"), "this checkout creates R8 or R9 packages only")
    names(stage, aot_tool=aot_tool)
    files = {"README.md": instructions(stage, aot_tool)}
    for source in source_names(aot_tool, stage):
        path = ROOT / source
        require(path.resolve(strict=True).is_relative_to(ROOT), f"external source {source}")
        files["sources/" + source] = path.read_bytes()
    for path, source in COPIES.items():
        files[path] = files["sources/" + source]
    for cfg, prefix in prefixes.items():
        prefix = prefix.resolve(strict=True)
        audit.audit_interface(prefix)
        audit.audit_archive(prefix)
        for name in installed(cfg, aot_tool):
            path = prefix / name
            require(path.resolve(strict=True).is_relative_to(prefix), f"external install {name}")
            files[f"{cfg}/{name}"] = path.read_bytes()
    files[f"{stage}-{FULL}"] = manifest(files, "sources/")
    files[FULL] = manifest(files)
    validate(files, stage)
    return files


def encode(files):
    # Fixed ordering and timestamps make repeated packing of identical inputs stable.
    stream = io.BytesIO()
    with ZipFile(stream, "w") as archive:
        for name in sorted(files):
            archive.writestr(ZipInfo(name), files[name], compress_type=ZIP_DEFLATED)
    return stream.getvalue()


def verify(data, stage, pin=None):
    if pin is not None:
        require(digest(data) == pin.lower(), "ZIP SHA-256 mismatch")
    with ZipFile(io.BytesIO(data)) as archive:
        entries = archive.infolist()
        expected = names(stage, archive.namelist())
        require(len(entries) == len(expected) and
                {item.orig_filename for item in entries} == expected and
                {item.filename for item in entries} == expected, "ZIP inventory mismatch")
        files = {entry.filename: archive.read(entry) for entry in entries}
    validate(files, stage)
    return files


def extract(files, target):
    target.mkdir()
    for name, data in files.items():
        path = target / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as stream:
            stream.write(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", required=True)
    parser.add_argument("--debug", type=Path)
    parser.add_argument("--release", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path)
    mode.add_argument("--verify", type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--extract", type=Path)
    parser.add_argument("--aot-tool", action="store_true", help="include or require the R6+ CLI and private headers")
    args = parser.parse_args()
    if args.out:
        if not args.debug or not args.release or args.sha256 is not None or args.extract:
            parser.error("--out needs --debug and --release only")
        if args.out.exists() or args.out.suffix.lower() != ".zip":
            parser.error("--out requires a new .zip file")
        data = encode(collect(args.stage, {"Debug": args.debug, "Release": args.release}, args.aot_tool))
        files = verify(data, args.stage)
        with args.out.open("xb") as stream:
            stream.write(data)
    else:
        if args.debug or args.release:
            parser.error("--verify takes no install prefixes")
        data = args.verify.read_bytes()
        files = verify(data, args.stage, args.sha256)
        require(not args.aot_tool or extended(files), "missing optional offline SDK")
        if args.extract:
            extract(files, args.extract)
    source_count = sum(path.startswith("sources/") for path in files)
    print(f"{args.stage} local SDK: {len(files)} files, {source_count} sources")
    print(f"{digest(data)}  {(args.out or args.verify).name}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, BadZipFile, RuntimeError, ValueError) as error:
        sys.exit(f"SDK check failed: {error}")
