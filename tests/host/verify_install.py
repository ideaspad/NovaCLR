"""Run CTest and external C11/C++17 hosts with Ninja and MSVC or GCC.

Use --install PREFIX --config Release --probe Probe.dll to check a trusted
CMake installation without rebuilding NovaCLR or invoking the .NET SDK.
Add --corelib FILE --scalar Scalar.dll for an MSVC SDK extension installation.
Omit the installation options to build and verify both configurations with .NET 10.
"""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CONTEXT_OK = b"TASK-002 context smoke OK"
SCALAR_OK = b"TASK-004 NovaCLR Clamp C01=0,4,10 C02=10 edges=49 seed=0x4e434c52 pairs=256 OK"
BATCH_OK = b"TASK-010 batch consumer OK"


def run(cwd, *args, capture=False, timeout=180, env=None):
    command = [str(arg) for arg in args]
    print("+", subprocess.list2cmdline(command), flush=True)
    return subprocess.run(command, cwd=cwd, check=True, timeout=timeout, env=env,
                          stdout=subprocess.PIPE if capture else None).stdout


def configure(work, source, build, toolchain, config, *options):
    cc, cxx = ("cl", "cl") if toolchain == "msvc" else ("gcc", "g++")
    run(work, "cmake", "-S", source, "-B", build, "-G", "Ninja",
        f"-DCMAKE_BUILD_TYPE={config}", f"-DCMAKE_C_COMPILER={cc}",
        f"-DCMAKE_CXX_COMPILER={cxx}", *options, timeout=600)


def verify(work, toolchain, config):
    print(f"--- {toolchain} {config} ---", flush=True)
    configure(work, ROOT, "build", toolchain, config, "-DBUILD_TESTING=ON")
    run(work, "cmake", "--build", "build", "--parallel", "5", timeout=900)
    if toolchain == "msvc":
        # A mismatched localized /showIncludes prefix can leave a successful
        # first build with no dependency edges and unsafe incremental builds.
        deps = run(work, "ninja", "-C", "build", "-t", "query",
                   "CMakeFiles/novaclr.dir/src/host/invoke.cpp.obj", capture=True)
        if b"interp/execute.h" not in deps.replace(b"\\", b"/"):
            raise RuntimeError("Ninja did not track invoke.cpp -> interp/execute.h")
    run(work, "ctest", "--test-dir", "build", "--parallel", "3", "--output-on-failure",
        "--no-tests=error", timeout=1200)
    # Move the prefix before use to catch embedded build or install paths.
    run(work, "cmake", "--install", "build", "--prefix", work / "staged")
    (work / "staged").rename(work / "install")

    if not (work / "install/include/novaclr.h").is_file():
        raise RuntimeError("Missing installed novaclr.h")
    verify_consumer(work, toolchain, config, "docs/examples/context_consumer.c", CONTEXT_OK)
    probe = work / "build/fixtures/original/Probe.dll"
    if not probe.is_file():
        raise RuntimeError("Missing original Probe.dll fixture")
    verify_consumer(work, toolchain, config, "tests/metadata/loader_consumer.c",
                    b"TASK-003 loader consumer OK", probe)
    verify_consumer(work, toolchain, config, "tests/scalar/scalar_consumer.c", SCALAR_OK, probe)
    verify_consumer(work, toolchain, config, "tests/scalar/batch_consumer.c", BATCH_OK, probe)
    verify_cmake_consumers(work, toolchain, config, probe, work / "install")


def configure_consumers(work, toolchain, config, prefix, *, extensions=False, orders=False, postfix=""):
    if (prefix / "manifest.json").exists():
        if (prefix / "base/manifest.json").is_file():
            raise RuntimeError("Use full_sdk.py verify PACKAGE --sha256 PIN --corelib FILE --cpp "
                               "for an extension SDK")
        raise RuntimeError("Use local_sdk.py verify PACKAGE --sha256 PIN --cpp for a base SDK")
    if not (prefix / "lib/cmake/NovaCLR/NovaCLRConfig.cmake").is_file():
        raise RuntimeError("Missing NovaCLRConfig.cmake in the requested installation")
    archive = f"novaclr{postfix}.lib" if toolchain == "msvc" else f"libnovaclr{postfix}.a"
    expected_paths = [prefix / "lib" / archive, prefix / "include"]
    # An inherited NovaCLR_ROOT outranks CMAKE_PREFIX_PATH. Point find_package
    # at this installation and still check every path it actually resolved.
    options = [f"-DNovaCLR_DIR={prefix / 'lib/cmake/NovaCLR'}"]
    if extensions:
        options.append("-DNOVACLR_VERIFY_SDK_EXTENSIONS=ON")
        expected_paths.extend(prefix / "lib" / f"novaclr_{name}{postfix}.lib" for name in ("bcl", "bcl_aot"))
    if orders:
        options.append("-DNOVACLR_VERIFY_ORDERS=ON")
    build = work / "cmake-consumers"
    configure(work, ROOT / "tests/host/cmake_consumer", build, toolchain, config, *options)
    resolved = (build / f"package-{config}.txt").read_text(encoding="utf-8").splitlines()
    if [Path(path) for path in resolved] != expected_paths:
        raise RuntimeError(f"Wrong NovaCLR imported target paths: {resolved!r}")
    return build


def verify_cmake_consumers(work, toolchain, config, probe, prefix, corelib=None, scalar=None, postfix=""):
    if not probe.is_file():
        raise RuntimeError(f"Missing Probe.dll input: {probe}")
    if corelib is not None:
        sys.path.insert(0, str(ROOT / "tools/sdk"))
        import full_sdk
        full_sdk.check_core(corelib)
        if not scalar or not scalar.is_file():
            raise RuntimeError("Missing Scalar.dll input")
    build = configure_consumers(work, toolchain, config, prefix,
                                extensions=corelib is not None, postfix=postfix)
    run(work, "cmake", "--build", build, "--parallel", "1")
    # Both front ends consume the same bytes, away from the compiler outputs.
    isolated = work / "cmake-run"
    isolated.mkdir()
    shutil.copyfile(probe, isolated / "Probe.dll")
    env = None
    if toolchain == "msvc" and config == "Release":
        system = os.environ["SystemRoot"]
        env = {"SystemRoot": system, "PATH": str(Path(system) / "System32")}
    cases = [
        ("context_consumer", "C++17", CONTEXT_OK, ()),
        ("scalar_consumer", "C11", SCALAR_OK, ("Probe.dll",)),
        ("batch_consumer", "C11", BATCH_OK, ("Probe.dll",)),
        ("scalar_consumer_cpp", "C++17", SCALAR_OK, ("Probe.dll",)),
        ("batch_consumer_cpp", "C++17", BATCH_OK, ("Probe.dll",)),
    ]
    if corelib is not None:
        shutil.copyfile(scalar, isolated / "Scalar.dll")
        bcl = b"NOVACLR CORELIB PASS\nNOVACLR BCL PASS"
        for suffix, language in (("c", "C11"), ("cpp", "C++17")):
            cases.append((f"bcl_{suffix}", language, bcl, (corelib, "Probe.dll")))
            cases.append((f"bcl_aot_{suffix}", language, bcl + b"\nNOVACLR AOT PASS",
                          (corelib, "Probe.dll", "Scalar.dll")))
    for target, language, expected, args in cases:
        executable = isolated / f"{target}.exe"
        shutil.copyfile(build / executable.name, executable)
        check_host(executable, config, f"CMake {language}", expected, *args, env=env)


def verify_consumer(work, toolchain, config, relative_source, expected, *args):
    # Keep quoted includes away from both the checkout and the build tree.
    source = Path(relative_source).name
    consumer = work / Path(source).stem
    consumer.mkdir()
    shutil.copyfile(ROOT / relative_source, consumer / source)
    if toolchain == "msvc":
        runtime = "/MDd" if config == "Debug" else "/MD"
        run(consumer, "cl", "/nologo", "/TC", "/std:c11", runtime, "/W4", "/WX", "/utf-8",
            "/I../install/include", source, "/Feconsumer.exe", "/link", "../install/lib/novaclr.lib")
    else:
        run(consumer, "gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-I../install/include", "-c", source, "-o", "external.o")
        run(consumer, "g++", "external.o", "../install/lib/libnovaclr.a", "-o", "consumer.exe")
    check_host(consumer / "consumer.exe", config, "H08", expected, *args)


def check_host(executable, config, mode, expected, *args, env=None):
    output = run(executable.parent, executable, *args, capture=True, env=env)
    if output.splitlines() != expected.splitlines():
        raise RuntimeError(f"Unexpected {executable} output: {output!r}")
    print(f"{config} {mode}: {expected.decode('ascii')}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--toolchain", required=True, choices=("msvc", "gcc"))
    parser.add_argument("--install", type=Path, help="trusted existing CMake installation")
    parser.add_argument("--config", choices=("Debug", "Release"), help="installed configuration")
    parser.add_argument("--postfix", default="", help="expected CMake archive postfix, e.g. d for Debug")
    parser.add_argument("--probe", type=Path, help="original compiled Probe.dll for --install")
    parser.add_argument("--corelib", type=Path, help="pinned external CoreLib for SDK extension tests")
    parser.add_argument("--scalar", type=Path, help="Scalar.dll paired with the installed AOT extension")
    args = parser.parse_args()
    existing = (args.install, args.config, args.probe)
    if any(existing) and not all(existing):
        parser.error("supply --install, --config and --probe together")
    if args.postfix and (not args.install or any(c in args.postfix for c in "/\\:;")):
        parser.error("supply --postfix only with --install and without path separators")
    if (args.corelib or args.scalar) and not (
            args.install and args.corelib and args.scalar and args.toolchain == "msvc"):
        parser.error("supply --corelib and --scalar together with --install and --toolchain msvc")
    temp = Path(tempfile.gettempdir()).resolve()
    if temp.is_relative_to(ROOT):
        parser.error("Choose a temporary directory outside the checkout")
    configs = (args.config,) if args.install else ("Debug", "Release")
    for config in configs:
        work = Path(tempfile.mkdtemp(prefix=f"NovaCLR {config} ", dir=temp))
        try:
            if args.install:
                verify_cmake_consumers(work, args.toolchain, config,
                                       args.probe.resolve(), args.install.resolve(),
                                       args.corelib.resolve() if args.corelib else None,
                                       args.scalar.resolve() if args.scalar else None, args.postfix)
            else:
                verify(work, args.toolchain, config)
            if work.resolve().parent != temp or work.is_symlink():
                raise RuntimeError("Temporary directory changed during verification")
            shutil.rmtree(work)
        except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
            if getattr(exc, "stdout", None):
                print(f"Output: {exc.stdout!r}", file=sys.stderr)
            print(f"FAILED {config}: {exc}\nRetained directory: {work}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
