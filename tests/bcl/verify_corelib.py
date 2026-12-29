"""From an x64 Developer PowerShell: python tests/bcl/verify_corelib.py."""

import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
COMMON = [
    "src/base/sha256.cpp", "src/bcl/net10/corelib.cpp",
    "src/metadata/assembly_refs.cpp",
    "src/bcl/net10/class_layout.cpp", "src/gc/heap.cpp", "src/metadata/pe.cpp",
    "src/metadata/tables.cpp", "src/metadata/image.cpp", "src/metadata/signature.cpp",
]


def main():
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve().parent
    core = dotnet / "shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll"
    reference = dotnet / "packs/Microsoft.NETCore.App.Ref/10.0.10/ref/net10.0/System.Runtime.dll"
    if not core.is_file() or not reference.is_file():
        raise SystemExit("Install Microsoft.NETCore.App 10.0.10 win-x64 and its reference pack")
    if not shutil.which("cl"):
        raise SystemExit("Requires the x64 MSVC developer environment")
    work = Path(tempfile.mkdtemp(prefix="novaclr-bcl-"))
    try:
        subprocess.run(["dotnet", "--version"], cwd=work, check=True, timeout=60)
        shutil.copytree(ROOT / "docs/examples/Probe", work / "Probe",
                        ignore=shutil.ignore_patterns("bin", "obj"))
        subprocess.run(["dotnet", "build", "Probe/Probe.csproj", "-c", "Release",
                        "-o", "out", "--nologo"], cwd=work, check=True, timeout=180)
        probe = work / "out/Probe.dll"
        for path in (core, reference, probe):
            print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
        flags = ["cl", "/std:c++17", "/W4", "/WX", "/EHsc", "/utf-8", "/O2",
                 "/DNDEBUG", "/I" + str(ROOT / "src"), "/I" + str(ROOT / "docs/contracts")]
        subprocess.run([*flags, ROOT / "tests/bcl/corelib_test.cpp",
                        *(ROOT / item for item in COMMON), "/Fe:corelib_test.exe"],
                       cwd=work, check=True, timeout=180)
        subprocess.run([work / "corelib_test.exe", core, reference, probe],
                       cwd=work, check=True, timeout=90)
        # The two execution backends both have execute.cpp. Keep distinct objects.
        subprocess.run([*flags, "/c", ROOT / "src/vm/objects/execute.cpp", "/Foobject_exec.obj"],
                       cwd=work, check=True, timeout=180)
        subprocess.run([*flags, ROOT / "tests/objects/object_test.cpp", ROOT / "src/ir/program.cpp",
                        ROOT / "src/interp/execute.cpp", "object_exec.obj",
                        *(Path(item).stem + ".obj" for item in COMMON), "/Fe:object_test.exe"],
                       cwd=work, check=True, timeout=180)
        subprocess.run([work / "object_test.exe", probe, core],
                       cwd=work, check=True, timeout=90)
    except BaseException:
        print("Retained failed build in", work, flush=True)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
