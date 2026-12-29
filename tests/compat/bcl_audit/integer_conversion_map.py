"""Create reproducible .NET integer conversion inputs for Windows x64.

Python 3.11, SDK 10.0.403, .NET 10.0.14. Run from the checkout root:
python -B tests/compat/bcl_audit/integer_conversion_map.py --out NEW --test EXE
EXE is integer_conversion_map_test.cpp linked against NovaCLR. Omit --test
for Microsoft-only generation. Use --verify DIR to verify saved reports
without running a DLL. Errors exit nonzero. All files have no header.

targets.tsv: source tag, destination tag, mode, entry, from operand and
physical target, to operand and physical target. Both edges are potential.
bodies.tsv: MethodDef, owner, attributes, implementation flags, signature,
local signature ('-' if absent), unmodified IL bytes. All encoded as hex.
cases.tsv: source tag, destination tag, input, saturating result, truncating
result. Values are hex low storage bits, zero-padded to sixteen digits.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


REPORTS = {
    "targets.tsv": "121b011e63090f820205482028e3194d3eda6345856211e28deaa10e785da1f2",
    "bodies.tsv": "d88f935fcf1da952deb21ad451883a7f2ed0f919a698b41ab935f2d23175d6f6",
    "cases.tsv": "5507564b16173980f0f7996357695fc86a50ad7cd93e758dde0e9423f7a8a245",
}


def generate(out, test):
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
    source = Path(__file__).resolve().with_name("integer_conversion_map.cs.in")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "ConversionMap.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14",
                    "-deterministic+", "-optimize+", "-warnaserror+", "-out:ConversionMap.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], source],
                   cwd=out, check=True, timeout=180)
    subprocess.run([dotnet, "ConversionMap.dll", core], cwd=out, check=True, timeout=120)
    check_files(out, REPORTS)
    if test:
        subprocess.run([test.resolve(), core, out / "targets.tsv", out / "bodies.tsv"],
                       cwd=out, check=True, timeout=300)
    check_files(runtime, {core.name: IMAGES[core.name]})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--out", type=Path)
    action.add_argument("--verify", type=Path)
    parser.add_argument("--test", type=Path)
    args = parser.parse_args()
    if args.verify and args.test:
        parser.error("--test requires --out")
    try:
        if args.out:
            generate(args.out.resolve(), args.test)
        check_files(args.out or args.verify, REPORTS)
        print("Microsoft reference verified: 242 closed targets, 66 bodies, 2101 raw inputs")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Integer conversion audit failed: {error}\n")
