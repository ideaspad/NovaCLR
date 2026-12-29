"""Exercise genuine two-parameter constrained Half.Create* calls using the existing ABI.

Build half_constrained.cpp with /MD /W4 /WX /std:c++17 /EHsc /utf-8 and
the matching static library. For trace assertions also compile the two
execute.cpp files, linked_conversion.cpp and this host with both
NOVACLR_BCL_AUDIT and NOVACLR_PRIORITY_TRACE. Use a fresh output directory.

python -B half_constrained.py --out REF
python -B half_constrained.py --replay REF --host HOST
"""
import argparse
from pathlib import Path
import json
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files

RUNTIME = {
    "System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"],
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--host", type=Path)
    args = parser.parse_args()
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    data = (args.replay or args.out).resolve()
    source = Path(__file__).with_name("HalfConstrained.cs.in").read_bytes()
    if args.out:
        data.mkdir(parents=True)
        compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
        refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
        (data / "HalfConstrained.cs").write_bytes(source)
        config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                     "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
        (data / "HalfConstrained.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
        subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-optimize+",
                        "-deterministic+", "-warnaserror+", "-out:HalfConstrained.dll",
                        *["-r:" + str(path) for path in sorted(refs.glob("*.dll"))], "HalfConstrained.cs"],
                       cwd=data, check=True, timeout=180)
        with (data / "oracle.tsv").open("xb") as stream:
            subprocess.run([dotnet, "HalfConstrained.dll"], stdout=stream, cwd=data, check=True, timeout=120)
    if (data / "HalfConstrained.cs").read_bytes() != source:
        raise ValueError("stale reference source")
    if len((data / "oracle.tsv").read_text().splitlines()) != 150:
        raise ValueError("incomplete .NET reference")
    if args.host:
        subprocess.run([args.host.resolve(), data / "HalfConstrained.dll", runtime / "System.Runtime.dll",
                        runtime / "System.Private.CoreLib.dll", data / "oracle.tsv"], check=True, timeout=180)


if __name__ == "__main__":
    main()
