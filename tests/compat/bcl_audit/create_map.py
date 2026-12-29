"""Microsoft-only CreateChecked<int> dispatch and IL audit for Windows x64.

With Python 3.11, .NET SDK 10.0.403 and runtime 10.0.14, run
python -B tests/compat/bcl_audit/create_map.py --out NEW
or use --verify DIRECTORY to check saved evidence without executing a DLL.
Exit 0 on a complete match. Preserve the output directory on failure.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


REPORT = "create-map.txt"
EXPECTED = {REPORT: "98d6785ca780abd0f28df0a80fdf0b1f2769d993ede4772f4a759620ae5efffc"}


def generate(out):
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet is required")
    root = Path(dotnet).resolve().parent
    runtime = root / "shared/Microsoft.NETCore.App" / PATCH
    compiler = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    check_files(runtime, IMAGES)
    out.mkdir(parents=True)
    source = Path(__file__).resolve().with_name("create_map.cs.in")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "CreateMap.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14",
                    "-deterministic+", "-optimize+", "-warnaserror+", "-out:CreateMap.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], source],
                   cwd=out, check=True, timeout=120)
    with (out / REPORT).open("xb") as report:
        subprocess.run([dotnet, "CreateMap.dll", runtime], stdout=report,
                       cwd=out, check=True, timeout=60)
    check_files(runtime, IMAGES)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path, help="generate and verify in a new directory")
    mode.add_argument("--verify", type=Path, help="verify a saved report offline")
    args = parser.parse_args()
    directory = args.out or args.verify
    try:
        if args.out:
            generate(args.out.resolve())
        check_files(directory, EXPECTED)
        print(f"Microsoft .NET {PATCH} CreateChecked<int> reference, 3 bindings and 15 inputs")
        for line in (directory / REPORT).read_text(encoding="utf-8").splitlines():
            if line.startswith("implementation "):
                print(line)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"CreateChecked audit failed: {error}\n")


if __name__ == "__main__":
    main()
