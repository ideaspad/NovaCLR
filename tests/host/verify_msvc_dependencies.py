"""Check MSVC incremental builds with three private objects and the real NovaCLR rules.

In an x64 MSVC developer shell, run python -B tests/host/verify_msvc_dependencies.py.
Requires CMake, Ninja, Python 3.11+ and cl with /sourceDependencies. Pass --out NEW
to retain the fixture. Any unexpected compilation or missing dependency exits nonzero.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


# This hook runs at the end of project(NovaCLR). Only the header inventory points
# to the fixture. The root still loads its own dependency writer and target rules.
HOOK = r"""
set(PROJECT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}")
if(NOVACLR_MSVC_SOURCE_DEPENDENCIES)
    set(CMAKE_NINJA_FORCE_RESPONSE_FILE ON)
endif()
function(add_dependency_probe)
    set(dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    add_library(dependency_probe OBJECT EXCLUDE_FROM_ALL
        "${dir}/src/consumer.cpp" "${dir}/src/public.c" "${dir}/src/other.cpp")
    target_include_directories(dependency_probe PRIVATE "${dir}/docs/contracts")
    novaclr_configure_target(dependency_probe)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/probe-objects.txt"
        CONTENT "$<JOIN:$<TARGET_OBJECTS:dependency_probe>,\n>\n")
endfunction()
cmake_language(DEFER CALL add_dependency_probe)
"""
PRIVATE = """#if __has_include("新增 依赖 #$.inc")
#include "新增 依赖 #$.inc"
#else
#include "detail file.inc"
#endif
"""


def verify(root, out):
    source, build = out / "probe source", out / "probe build"
    code = source / "src"
    code.mkdir(parents=True)
    header = source / "docs/contracts/novaclr.h"
    header.parent.mkdir(parents=True)
    hook = source / "probe.cmake"
    hook.write_text(HOOK, encoding="utf-8")
    header.write_text("#define PUBLIC_VALUE 1\n", encoding="utf-8")
    detail, optional = code / "detail file.inc", code / "新增 依赖 #$.inc"
    detail.write_text("#define DETAIL 1\n", encoding="utf-8")
    (code / "private.h").write_text(PRIVATE, encoding="utf-8")
    (code / "consumer.cpp").write_text(
        '#include "private.h"\n#include "novaclr.h"\nint read_value(){return PUBLIC_VALUE+DETAIL;}\n',
        encoding="utf-8")
    (code / "public.c").write_text(
        '#include "novaclr.h"\nint public_value(void){return PUBLIC_VALUE;}\n', encoding="utf-8")
    (code / "other.cpp").write_text("int other(){return 7;}\n", encoding="utf-8")

    def run(*args, expect_error=False):
        proc = subprocess.run(["cmake", *args], cwd=out, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=240)
        with (out / "commands.log").open("ab") as log:
            log.write(proc.stdout)
        if (proc.returncode != 0) != expect_error:
            raise RuntimeError(proc.stdout.decode("utf-8", "replace"))
        return proc.stdout

    def configure(*flags):
        run("-S", root, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
            "-DBUILD_TESTING=OFF", f"-DCMAKE_PROJECT_NovaCLR_INCLUDE={hook}", *flags)
        listed = (build / "probe-objects.txt").read_text(encoding="utf-8").splitlines()
        return {Path(p).name: Path(p) for p in listed}

    def snapshot():
        return {name: p.stat().st_mtime_ns for name, p in objects.items() if p.is_file()}

    def check(label, expected):
        before = snapshot()
        run("--build", build, "--target", "dependency_probe", "-j1", "--", "-d", "keeprsp")
        after = snapshot()
        changed = {name for name, stamp in after.items() if before.get(name) != stamp}
        if changed != expected or after.keys() != all_units:
            raise RuntimeError(f"{label} expected {expected}, rebuilt {changed}, present {after.keys()}")
        print(label, sorted(changed), flush=True)

    consumer = {"consumer.cpp.obj"}
    public = consumer | {"public.c.obj"}
    all_units = public | {"other.cpp.obj"}
    objects = configure()
    check("default", all_units)
    detail.write_text("#define DETAIL 2\n", encoding="utf-8")
    check("default .inc", all_units)
    objects = configure("-DNOVACLR_MSVC_SOURCE_DEPENDENCIES=ON",
                        f"-DPython3_EXECUTABLE={sys.executable}")
    check("precise", all_units)
    if not all(Path(str(p) + ".rsp").is_file() for p in objects.values()):
        raise RuntimeError("missing compiler response files")
    check("unchanged", set())
    detail.write_text("#define DETAIL 3\n", encoding="utf-8")
    check("nested .inc", consumer)
    header.write_text("#define PUBLIC_VALUE 2\n", encoding="utf-8")
    check("public header", public)
    optional.write_text("#define DETAIL 4\n", encoding="utf-8")
    check("new header", all_units)
    optional.write_text("#define DETAIL 5\n", encoding="utf-8")
    check("Chinese include", consumer)
    detail.write_text("#define DETAIL 6\n", encoding="utf-8")
    check("inactive include", set())
    optional.unlink()
    check("removed header", all_units)
    detail.unlink()
    error = run("--build", build, "--target", "dependency_probe", "-j1", expect_error=True)
    if b"C1083" not in error or objects["consumer.cpp.obj"].exists():
        raise RuntimeError("missing include did not invalidate the dependent object")
    detail.write_text("#define DETAIL 7\n", encoding="utf-8")
    check("restored header", all_units)
    check("recovered", set())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True, exist_ok=False)
    folder = args.out.resolve() if args.out else Path(tempfile.mkdtemp(prefix="novaclr-deps-"))
    print("Working directory", folder, flush=True)
    verify(args.root.resolve(), folder)
    if not args.out:
        shutil.rmtree(folder)
    print("PASS MSVC incremental dependencies")
