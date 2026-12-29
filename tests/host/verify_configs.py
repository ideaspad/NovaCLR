"""Check find_package configuration selection against a trusted base Release install.

Uses a separate temporary copy for metadata mutations. This test does not link
or execute Debug code. Run verify_install.py for actual host execution.
"""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


PROJECT = """cmake_minimum_required(VERSION 3.20)
project(NovaCLRImport LANGUAGES C)
find_package(NovaCLR CONFIG REQUIRED)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/archive-$<CONFIG>.txt"
    CONTENT "$<TARGET_FILE:NovaCLR::novaclr>")
"""
COLLISION = """set_property(TARGET NovaCLR::novaclr APPEND PROPERTY IMPORTED_CONFIGURATIONS DEBUG)
set_property(TARGET NovaCLR::novaclr PROPERTY IMPORTED_LOCATION_DEBUG
    "${_IMPORT_PREFIX}/lib/novaclr.lib")
"""


def verify(prefix, work):
    directory = Path("lib/cmake/NovaCLR")
    metadata = prefix / directory
    fragments = list(metadata.glob("NovaCLRTargets-*.cmake"))
    if (prefix / "manifest.json").exists() or len(fragments) != 1 or (
            fragments[0].name.lower() != "novaclrtargets-release.cmake"):
        raise ValueError("expected an ordinary Release-only CMake installation")
    stage = work / "stage"
    shutil.copytree(metadata, stage / directory)
    library = Path("lib/novaclr.lib")
    shutil.copyfile(prefix / library, stage / library)
    (stage / "include").mkdir()
    shutil.copyfile(prefix / "include/novaclr.h", stage / "include/novaclr.h")
    relocated = work / "relocated install"
    stage.rename(relocated)
    (work / "CMakeLists.txt").write_text(PROJECT, encoding="utf-8")
    build = work / "build"

    def configure(configs, rejection=None, *options):
        command = ["cmake", "-S", work, "-B", build, "-G", "Ninja Multi-Config",
                   "-DCMAKE_C_COMPILER=cl", f"-DCMAKE_CONFIGURATION_TYPES={configs}",
                   f"-DNovaCLR_DIR={relocated / directory}", *options]
        result = subprocess.run(command, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                env={**os.environ, "NovaCLR_ROOT": str(prefix)}, timeout=600)
        text = result.stdout.decode("utf-8", errors="replace")
        if rejection:
            if result.returncode == 0 or rejection not in " ".join(text.split()):
                raise RuntimeError(f"expected {rejection!r}, got {text}")
            print(f"Rejected {configs} for {rejection}")
            return
        if result.returncode:
            raise RuntimeError(text)
        for name in configs.split(";"):
            path = (build / f"archive-{name}.txt").read_text(encoding="utf-8")
            if Path(path) != relocated / library:
                raise RuntimeError(f"wrong relocated archive for {name}: {path}")

    configure("Release")
    configure("Debug;Release", "No NovaCLR import for Debug")
    configure("RelWithDebInfo", None, "-DCMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO=Release")
    # Model the stale second export left by two installs to the same filename.
    (relocated / directory / "NovaCLRTargets-debug.cmake").write_text(COLLISION, encoding="utf-8")
    configure("Debug;Release", "configurations share an archive")
    print("NovaCLR relocated Release import, mapping and configuration rejections OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", type=Path, required=True, help="MSVC base Release prefix")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="NovaCLR configs ") as temp:
        verify(args.install.resolve(), Path(temp))
