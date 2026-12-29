"""Emit a .NET reference and optionally verify the NovaCLR metadata resolver.

Windows x64, Python 3.11, .NET SDK 10.0.403 + runtime 10.0.14.
python -B tests/compat/bcl_audit/static_integer_map.py --out NEW [--test EXE]
Build EXE from static_integer_map_test.cpp against the implementation library.
Exit 0 on success. The optional executable does not execute managed code.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


def generate(out, test):
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet is required")
    root = Path(dotnet).resolve().parent
    runtime = root / "shared/Microsoft.NETCore.App" / PATCH
    core = runtime / "System.Private.CoreLib.dll"
    compiler = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    images = {core.name: IMAGES[core.name],
              "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"}
    check_files(runtime, images)
    out.mkdir(parents=True)
    source = Path(__file__).resolve().with_name("static_integer_map.cs.in")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "IntegerMap.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14",
                    "-deterministic+", "-optimize+", "-warnaserror+", "-out:IntegerMap.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], source],
                   cwd=out, check=True, timeout=120)
    result = subprocess.run([dotnet, "IntegerMap.dll", core], cwd=out, check=True,
                            stdout=subprocess.PIPE, timeout=60, text=True, encoding="utf-8")
    targets = out / "targets.txt"
    targets.write_text(result.stdout, encoding="utf-8", newline="\n")
    check_files(out, {targets.name: "5959a932047429c398dff7dcaa7b12061e7fce9d3a5f5e570099f827503fb203"})
    print("Microsoft reference passed for 11 primitives, 44 static slots", flush=True)
    if test:
        subprocess.run([test.resolve(), out / "IntegerMap.dll", targets, runtime / "System.Runtime.dll", core],
                       cwd=out, check=True, timeout=180)
    check_files(runtime, images)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--test", type=Path)
    args = parser.parse_args()
    try:
        generate(args.out.resolve(), args.test)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Static integer map failed: {error}\n")
