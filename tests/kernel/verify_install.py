"""Verify the kernel installation from an x64 MSVC Developer shell.

python -B tests/kernel/verify_install.py --toolchain msvc [--out NEW_DIRECTORY]
Add --cases KernelCases.dll --probe Probe.dll to exercise the application DLLs.
Add --framework-dir DIR with both DLLs to enable the .NET 10.0.14 framework tests.
Add --aot-tool to audit the optional native package generator and private headers.
Add --calls Calls.dll with both DLLs for a single-image C11 provider test.
Requires Python 3.11+, CMake, Ninja, cl, lib and dumpbin. The default invokes no SDK.
Use --r5-dotnet PATH with --framework-dir to add the PowerShell 7 fixture drivers.
With both --r5-dotnet and --aot-tool, also exercise the installed static generator.
Returns zero only after both configurations and all negative controls pass.
"""
import argparse
from pathlib import Path
import re
import shutil
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from dependencies import audit, rules  # noqa: E402


def stage(work, tests, aot_tool):
    # Do not give the standalone build access to the legacy source list,
    # prebuilt artifacts, an old cache, or even the rest of this checkout.
    source = work / "源文件 tree"
    for relative in ("CMakeLists.txt", "cmake/NovaCLRConfig.cmake", "cmake/msvc_dependencies.py",
                     "src/aot/verified_batch.h", "src/aot/verified_batch.cpp",
                     *rules.production_files(aot_tool), *(f"tests/kernel/{path}" for path in tests.values())):
        dst = source / relative
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / relative, dst)
    consumer = work / "external C11"
    consumer.mkdir()
    for name in ("CMakeLists.txt", "main.c"):
        shutil.copy2(HERE / "consumer" / name, consumer)
    return source, consumer


def cmake(source, build, config, *options, expected_failure=False):
    return audit.run(build.parent, "cmake", "-S", source, "-B", build, "-G", "Ninja",
                     f"-DCMAKE_BUILD_TYPE={config}", "-DCMAKE_C_COMPILER=cl", *options,
                     expected_failure=expected_failure)


def build_and_test(build, names):
    audit.run(build, "cmake", "--build", build, timeout=600)
    log = audit.run(build, "ctest", "--test-dir", build, "-R", "^kernel[.]",
                    "--no-tests=error", "--output-on-failure", "-V", timeout=600)
    # Disabled and skipped tests also appear in verbose CTest output.
    passed = re.findall(r"^\s*\d+/\d+ Test\s+#\d+: kernel\.(\S+)\s+\.*\s+Passed\b", log, re.M)
    audit.require(sorted(passed) == sorted(names),
                  f"CTest expected {names}, passed {passed}\n{log}")
    print("CTest OK:", ", ".join(passed))


def refused(name, message, action, *args):
    try:
        action(*args)
    except audit.DependencyError as error:
        if message not in str(error):
            raise
        print(f"Expected rejection: {name} ({message})")
        return
    raise RuntimeError(f"audit accepted forbidden dependency: {name}")


def verify_one(work, source, consumer, config, tests, inputs, aot_tool):
    print(f"--- {config} ---", flush=True)
    build = work / config
    prefix = work / f"install-{config}"
    moved = work / f"迁移 SDK {config}"
    external = work / f"external-{config}"
    cmake(source, build, config, "-DCMAKE_CXX_COMPILER=cl", "-DBUILD_TESTING=ON",
          "-DNOVACLR_BUILD_AOT_TOOL=" + ("ON" if aot_tool else "OFF"),
          "-DNOVACLR_MSVC_SOURCE_DEPENDENCIES=ON", f"-DPython3_EXECUTABLE={sys.executable}", *inputs)
    build_and_test(build, tests)
    audit.audit_headers(source, build, aot_tool)
    audit.run(work, "cmake", "--install", build, "--prefix", prefix)
    prefix.rename(moved)
    audit.audit_targets(build, moved, config, tests, aot_tool)
    if aot_tool:
        help_text = audit.run(work, moved / "bin/ncr_aot.exe", "--help")
        audit.require("usage: ncr_aot" in help_text, "unexpected generator CLI")
    audit.audit_archive(moved)
    audit.audit_interface(moved)

    other = "Release" if config == "Debug" else "Debug"
    mismatch = cmake(consumer, work / f"mismatch-{config}", other,
                     f"-DCMAKE_PREFIX_PATH={moved}", expected_failure=True)
    audit.require("No NovaCLR import for" in mismatch, f"unexpected configuration error: {mismatch}")
    print(f"Expected rejection: {other} consumer of {config} package")
    cmake(consumer, external, config, f"-DCMAKE_PREFIX_PATH={moved}",
          "-DNOVACLR_CONSUMER_REPORT=ON")
    build_and_test(external, ("consumer",))
    audit.audit_consumer(consumer, external, moved)
    return build, moved, external


def negative_controls(work, source, consumer, build, moved, external):
    # Mutate only the disposable copy. Each bad input must compile, be refused
    # by the intended check, and pass the same check after recovery.
    private = source / "src/interp/内部 header.h"
    private.parent.mkdir(exist_ok=True)
    private.write_text("#pragma once\n", encoding="utf-8")
    # Both injected headers are legitimate elsewhere in the archive. The
    # loader must not depend on execution, nor preparation on active statics.
    for name, unit, injected in (
        ("transitive interpreter header", "metadata/cli_pe", "interp/slot_machine.h"),
        ("preparation reads VM statics", "prepare/call_plan", "vm/static_state.h"),
    ):
        bridge = source / f"src/{unit}.h"
        original = bridge.read_bytes()
        bridge.write_bytes(f'#include "{injected}"\n'.encode("ascii") + original)
        audit.run(work, "cmake", "--build", build)
        refused(name, f"header graph src/{unit}.cpp", audit.audit_headers, source, build)
        bridge.write_bytes(original)
        audit.run(work, "cmake", "--build", build)
        audit.audit_headers(source, build)

    # A C-compatible private include can compile without an include search
    # path. Inspect the real report even for a project outside the tree.
    main = consumer / "main.c"
    original = main.read_bytes()
    main.write_bytes(f'#include "{private.as_posix()}"\n'.encode("utf-8") + original)
    audit.run(work, "cmake", "--build", external)
    refused("consumer reads private header", "consumer headers",
            audit.audit_consumer, consumer, external, moved)
    main.write_bytes(original)
    build_and_test(external, ("consumer",))
    audit.audit_consumer(consumer, external, moved)

    # Even an unused private include directory exposes internals to future
    # callers. It will not appear in the /sourceDependencies JSON.
    client_cmake = consumer / "CMakeLists.txt"
    original = client_cmake.read_bytes()
    extra = f'\ntarget_include_directories(novaclr_consumer PRIVATE "{private.parent.as_posix()}")\n'
    client_cmake.write_bytes(original + extra.encode("utf-8"))
    audit.run(work, "cmake", "--build", external)
    refused("unused private include directory", "consumer search paths",
            audit.audit_consumer, consumer, external, moved)
    client_cmake.write_bytes(original)
    build_and_test(external, ("consumer",))
    audit.audit_consumer(consumer, external, moved)

    # A new C function in an existing object bypasses archive member checks.
    host = source / "src/host/api.cpp"
    original = host.read_bytes()
    host.write_bytes(original + b'\nextern "C" int unrelated_symbol() { return 0; }\n')
    prefix = work / "injected-symbol"
    audit.run(work, "cmake", "--build", build)
    audit.run(work, "cmake", "--install", build, "--prefix", prefix)
    refused("extra C symbol", "unrelated_symbol", audit.audit_archive, prefix)
    host.write_bytes(original)
    prefix = work / "recovered-symbol"
    audit.run(work, "cmake", "--build", build)
    audit.run(work, "cmake", "--install", build, "--prefix", prefix)
    audit.audit_archive(prefix)

    probe = source / "tools/aot/offline.cpp"
    probe.parent.mkdir(parents=True, exist_ok=True)
    probe.write_text("int offline_only() { return 7; }\n", encoding="utf-8")
    manifest = source / "CMakeLists.txt"
    original = manifest.read_bytes()
    for name, addition in [
        ("member", "target_sources(novaclr PRIVATE tools/aot/offline.cpp)"),
        ("link", "add_library(offline STATIC tools/aot/offline.cpp)\n"
                 "target_link_libraries(novaclr PRIVATE offline)\n"
                 "install(TARGETS offline EXPORT NovaCLRTargets ARCHIVE DESTINATION lib)"),
    ]:
        manifest.write_bytes(original + f"\n{addition}\n".encode("utf-8"))
        prefix = work / f"injected-{name}"
        audit.run(work, "cmake", "--build", build)
        audit.run(work, "cmake", "--install", build, "--prefix", prefix)
        if name == "member":
            refused("offline object", "archive members", audit.audit_archive, prefix)
        else:
            refused("offline target", "exported link interface", audit.audit_interface, prefix)
            wrong = work / "injected-consumer"
            cmake(consumer, wrong, "Release", f"-DCMAKE_PREFIX_PATH={prefix}",
                  "-DNOVACLR_CONSUMER_REPORT=ON")
            audit.run(work, "cmake", "--build", wrong)
            refused("transitive tool library", "consumer link inputs",
                    audit.audit_consumer, consumer, wrong, prefix)
        manifest.write_bytes(original)
        clean = work / f"recovered-{name}"
        audit.run(work, "cmake", "--build", build)
        audit.run(work, "cmake", "--install", build, "--prefix", clean)
        audit.audit_archive(clean)
        audit.audit_interface(clean)

    # Relink with the freshly recovered library, not the cached import.
    clean_build = work / "recovered-consumer"
    cmake(consumer, clean_build, "Release", f"-DCMAKE_PREFIX_PATH={clean}",
          "-DNOVACLR_CONSUMER_REPORT=ON")
    build_and_test(clean_build, ("consumer",))
    audit.audit_consumer(consumer, clean_build, clean)


def verify_checkout(work):
    # The unfiltered checkout and the default dependency path must yield
    # the same graph and package as the minimal source snapshot.
    build = work / "default"
    prefix = work / "default-sdk"
    mismatch = cmake(ROOT, work / "legacy-options", "Release", "-DCMAKE_CXX_COMPILER=cl",
                     "-DNOVACLR_SDK_EXTENSIONS=ON", expected_failure=True)
    audit.require("NOVACLR_SDK_EXTENSIONS is not available" in mismatch,
                  f"unexpected extension error: {mismatch}")
    print("Expected rejection: unavailable SDK extension requested")
    cmake(ROOT, build, "Release", "-DCMAKE_CXX_COMPILER=cl")
    build_and_test(build, rules.TESTS)
    audit.run(work, "cmake", "--install", build, "--prefix", prefix)
    audit.audit_targets(build, prefix, "Release", rules.TESTS)
    audit.audit_archive(prefix)
    audit.audit_interface(prefix)


def verify(work, cases, probe, framework_dir, r5_dotnet, aot_tool, calls):
    print(f"Kernel isolated verification: {work}", flush=True)
    verify_checkout(work)
    tests = rules.TESTS.copy()
    inputs = []
    if cases is not None:
        tests.update(rules.DLL_TESTS)
        fixture = work / "inputs"
        fixture.mkdir()
        for key, original, name in (("CASES", cases, "KernelCases.dll"), ("PROBE", probe, "Probe.dll")):
            copy = fixture / name
            shutil.copyfile(original, copy)
            inputs.append(f"-DNOVACLR_{key}={copy}")
        print("Application tests enabled with external KernelCases.dll and Probe.dll")
    else:
        print("No DLLs supplied: skipping", ", ".join(rules.DLL_TESTS))
    if framework_dir is not None:
        tests.update(rules.FRAMEWORK_TESTS)
        framework = work / "framework"
        framework.mkdir()
        for name in rules.FRAMEWORK_FILES:
            shutil.copyfile(framework_dir / name, framework / name)
        inputs.append(f"-DNOVACLR_FRAMEWORK_DIR={framework}")
        print("Framework tests enabled with", ", ".join(rules.FRAMEWORK_FILES))
    else:
        print("No framework supplied: skipping", ", ".join(rules.FRAMEWORK_TESTS))
    if calls is not None:
        tests.update(rules.CALLS_TESTS)
        target = work / "inputs/Calls.dll"
        shutil.copyfile(calls, target)
        inputs.append(f"-DNOVACLR_CALLS={target}")
    source, consumer = stage(work, tests, aot_tool)
    debug = verify_one(work, source, consumer, "Debug", tests, inputs, aot_tool)
    release = verify_one(work, source, consumer, "Release", tests, inputs, aot_tool)
    if r5_dotnet is not None:
        for config, (build, prefix, _) in (("Debug", debug), ("Release", release)):
            print(audit.run(work, "pwsh", "-NoProfile", "-File", HERE / "verify_r5.ps1",
                            "-Prefix", prefix, "-Configuration", config, "-Dotnet", r5_dotnet,
                            "-OutDir", work / f"r5-{config}"), flush=True)
            print(audit.run(work, "pwsh", "-NoProfile", "-File", HERE / "pal/verify_windows_locale.ps1",
                            "-TestExe", build / "kernel_windows_locale.exe", "-Dotnet", r5_dotnet,
                            "-OutDir", work / f"locale-{config}"), flush=True)
            print(audit.run(work, "pwsh", "-NoProfile", "-File", HERE / "collections/run.ps1",
                            "-Prefix", prefix, "-SourceRoot", source, "-Configuration", config,
                            "-Dotnet", r5_dotnet, "-Cases", fixture / "KernelCases.dll",
                            "-OutDir", work / f"collections-{config}"), flush=True)
            print(audit.run(work, "pwsh", "-NoProfile", "-File", HERE / "fill/verify_capabilities.ps1",
                            "-Prefix", prefix, "-SourceRoot", source, "-Configuration", config,
                            "-Dotnet", r5_dotnet, "-OutDir", work / f"capabilities-{config}"), flush=True)
            if aot_tool:
                print(audit.run(work, "pwsh", "-NoProfile", "-File", HERE / "aot/verify_package.ps1",
                                "-Prefix", prefix, "-Cases", cases.resolve(), "-Dotnet", r5_dotnet,
                                "-OutDir", work / f"generator-{config}"), flush=True)
                print(audit.run(work, "pwsh", "-NoProfile", "-File", HERE / "static/verify.ps1",
                                "-Prefix", prefix, "-Configuration", config, "-Dotnet", r5_dotnet,
                                "-Cases", cases.resolve(), "-OutDir", work / f"static-{config}"), flush=True)
    negative_controls(work, source, consumer, *release)
    print("Kernel Debug + Release installation and dependency controls OK")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--toolchain", choices=("msvc",), default="msvc")
    parser.add_argument("--aot-tool", action="store_true", help="test the static package generator SDK")
    parser.add_argument("--cases", type=Path, help="original KernelCases.dll, requires --probe")
    parser.add_argument("--probe", type=Path, help="original Probe.dll, requires --cases")
    parser.add_argument("--calls", type=Path, help="original Calls.dll, requires --cases and --probe")
    parser.add_argument("--r5-dotnet", type=Path, help="SDK 10.0.403 dotnet executable for R5 fixtures")
    parser.add_argument("--framework-dir", type=Path,
                        help="win-x64 .NET 10.0.14 runtime directory, requires --cases and --probe")
    parser.add_argument("--out", type=Path, help="preserve evidence in a new directory outside the checkout")
    options = parser.parse_args()
    if (options.cases is None) != (options.probe is None):
        parser.error("supply --cases and --probe together")
    if options.cases is not None:
        for filename in (options.cases, options.probe):
            if not filename.is_file():
                parser.error(f"missing fixture: {filename}")
        if options.cases.samefile(options.probe):
            parser.error("--cases and --probe must be different inputs")
    if options.calls is not None:
        if options.cases is None:
            parser.error("--calls requires --cases and --probe")
        if not options.calls.is_file() or any(options.calls.samefile(f) for f in (options.cases, options.probe)):
            parser.error("--calls requires a distinct Calls.dll input")
    if options.framework_dir is not None:
        if options.cases is None:
            parser.error("--framework-dir requires --cases and --probe")
        for name in rules.FRAMEWORK_FILES:
            if not (options.framework_dir / name).is_file():
                parser.error(f"missing framework file: {options.framework_dir / name}")
    if options.r5_dotnet is not None:
        if options.framework_dir is None or not options.r5_dotnet.is_file():
            parser.error("--r5-dotnet needs an executable path and --framework-dir")
        options.r5_dotnet = options.r5_dotnet.resolve()
        fx = options.r5_dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
        if not fx.is_dir() or not fx.samefile(options.framework_dir):
            parser.error("--r5-dotnet and --framework-dir must use the same framework directory")
    if options.out:
        work = options.out.resolve()
        if work.is_relative_to(ROOT):
            parser.error("--out must be outside the checkout")
        try:
            work.mkdir(parents=True, exist_ok=False)
        except FileExistsError:
            parser.error("--out must point to a new directory")
        verify(work, options.cases, options.probe, options.framework_dir, options.r5_dotnet,
               options.aot_tool, options.calls)
    else:
        if Path(tempfile.gettempdir()).resolve().is_relative_to(ROOT):
            parser.error("select a temporary directory outside the checkout")
        with tempfile.TemporaryDirectory(prefix="nova-kernel-") as tmp:
            verify(Path(tmp).resolve(), options.cases, options.probe, options.framework_dir,
                   options.r5_dotnet, options.aot_tool, options.calls)


if __name__ == "__main__":
    main()
