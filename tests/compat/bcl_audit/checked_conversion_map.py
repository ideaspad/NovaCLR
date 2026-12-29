"""Compare checked conversion binding with .NET 10.0.14 on Windows x64.

Python 3.11, SDK 10.0.403. From the checkout root run
python -B tests/compat/bcl_audit/checked_conversion_map.py --out NEW --test EXE
Build EXE from checked_conversion_map_test.cpp linked to NovaCLR.
Omit --test for the Microsoft reference only. Errors exit nonzero.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


def run(out, test):
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet is required")
    root = Path(dotnet).resolve().parent
    runtime = root / "shared/Microsoft.NETCore.App" / PATCH
    core = runtime / "System.Private.CoreLib.dll"
    compiler = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    check_files(runtime, {core.name: IMAGES[core.name]})
    out.mkdir(parents=True)
    source = Path(__file__).resolve().with_name("checked_conversion_map.cs.in")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "ConversionMap.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14",
                    "-deterministic+", "-optimize+", "-warnaserror+", "-out:ConversionMap.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], source],
                   cwd=out, check=True, timeout=120)
    result = subprocess.run([dotnet, "ConversionMap.dll", core], cwd=out, check=True,
                            stdout=subprocess.PIPE, timeout=90, text=True, encoding="utf-8")
    targets = out / "targets.txt"
    targets.write_text(result.stdout, encoding="utf-8", newline="\n")
    check_files(out, {targets.name: "65165493631ba70a96f724bac79cc3c021812d39494cd4ee59c06ee516f7412a"})
    print("Microsoft reference passed for 110 ordered integer pairs", flush=True)
    if test:
        subprocess.run([test.resolve(), core, targets], cwd=out, check=True, timeout=240)
    check_files(runtime, {core.name: IMAGES[core.name]})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--test", type=Path)
    args = parser.parse_args()
    try:
        run(args.out.resolve(), args.test)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Checked conversion map failed: {error}\n")
