"""Verify a selected AOT package in an x64 MSVC developer shell.

python -B tests/aot/wide_locals/verify.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR [EXTRA_DLL]
Requires the Release AOT compiler and bridge from the same build as novaclr.lib.
The optional unrelated DLL exercises single-image eligibility after another load.
"""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent


ROOTS = ("Signed", "Leaf", "Unsigned", "CheckedSigned", "CheckedUnsigned", "Divide", "Remainder",
         "Mixed", "Magnitude", "CheckedMagnitude", "SelectSigned", "SelectUnsigned",
         "CompareSigned", "CompareUnsigned", "SumSigned", "SumChecked",
         "ShiftSigned", "ShiftChecked", "ShiftLeft", "CallShift", "CallChecked", "CallCompare")
ROWS_PER_ROOT = 81


def selection(oracle):
    records = oracle.read_text(encoding="utf-8").splitlines()
    stride = ROWS_PER_ROOT + 1
    if len(records) != len(ROOTS) * stride:
        raise ValueError("incomplete wide-local oracle")
    tokens = []
    for index, name in enumerate(ROOTS):
        tag, token, method = records[index * stride].split()
        if tag != "token" or method != name or token in tokens:
            raise ValueError(("unexpected wide-local root", name, token, method))
        tokens.append(token)
    return tokens


def run(out, *args, capture=False, env=None):
    print(subprocess.list2cmdline(args), flush=True)
    return subprocess.run(args, cwd=out, check=True, timeout=600, env=env,
                          stdout=subprocess.PIPE if capture else None).stdout


def fixture(out):
    for name in ("Wide.cs", "Wide.csproj"):
        shutil.copyfile(HERE / name, out / name)
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    run(out, "dotnet", "--version", env=env)
    run(out, "dotnet", "build", "Wide.csproj", "-c", "Release", "-m:1",
        "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", env=env)
    data = run(out, "dotnet", "--fx-version", "10.0.14", "bin/Release/net10.0/Wide.dll",
               env=env, capture=True)
    (out / "oracle.txt").write_bytes(data)


def verify_native(root, tools, out, libraries, extra=None):
    app = out / "bin/Release/net10.0/Wide.dll"
    oracle = out / "oracle.txt"
    selected = selection(oracle)
    run(out, tools / "novaclr_aotc.exe", app, "generated.cpp", "native", *selected)
    run(out, "cl.exe", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/MD", "/O2", "/W4", "/WX",
        "/DNDEBUG", "/bigobj", f"/I{root / 'src'}", f"/I{root / 'docs/contracts'}",
        HERE / "wide_locals.cpp", "generated.cpp",
        tools / "novaclr_aot_bridge.lib", *libraries, "/Fe:wide_locals.exe")
    run(out, out / "wide_locals.exe", app, oracle)
    if extra is not None:
        run(out, out / "wide_locals.exe", app, oracle, extra)
    for path in (app, oracle, out / "generated.cpp"):
        print(hashlib.sha256(path.read_bytes()).hexdigest(), path, flush=True)


def main():
    if len(sys.argv) not in (5, 6):
        raise SystemExit(__doc__)
    root, tools, lib, out = (Path(arg).resolve() for arg in sys.argv[1:5])
    extra = Path(sys.argv[5]).resolve() if len(sys.argv) == 6 else None
    out.mkdir(parents=True)
    os.environ.update(TEMP=str(out), TMP=str(out))
    fixture(out)
    verify_native(root, tools, out, [lib], extra)


if __name__ == "__main__":
    main()
