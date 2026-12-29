"""Static .NET 10.0.14 Windows x64 Sum metadata audit, not a runtime trace.

With Python 3.11 and the 10.0.403 SDK, run
python tests/compat/bcl_audit/sum_il.py --out NEW
or recheck a saved inventory with --verify DIRECTORY. Exit 0 only on a
complete match. Output directory must be new so failures preserve prior runs.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess


SDK = "10.0.403"
PATCH = "10.0.14"
IMAGES = {
    "System.Linq.dll": "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
# Snapshot of the static reflection inventory for the images above.
# Includes local signatures, exception ranges, both closed vector bodies, raw
# MethodSpec/MemberRef blobs and every first-hop external definition.
REPORTS = {
    "sum-il.txt": "440af7d1ff58920ad31f4292df0ba300b9f1ba85a02923cb4dd57542d3217bad",
    "sum-methods.tsv": "236a68fd264f8faf528674389a6b16e49544c5cc779d4aa283ca2f0ad00ca8a8",
    "sum-sites.tsv": "b0f3c56c394c7c829649c3b8b773153db1bafcb40c2cc6fc172ac13659e913c1",
}


def check_files(directory, expected):
    for name, digest in expected.items():
        with (directory / name).open("rb") as stream:
            actual = hashlib.file_digest(stream, "sha256").hexdigest()
        if actual != digest:
            raise ValueError(f"{name}: SHA256 {actual}, expected {digest}")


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
    source = Path(__file__).resolve().with_name("SumIl.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "SumIl.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14",
                    "-define:SUM_IL", "-optimize+", "-warnaserror+", "-out:SumIl.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], source],
                   cwd=out, check=True, timeout=120)
    with (out / "sum-il.txt").open("xb") as report:
        subprocess.run([dotnet, "SumIl.dll", runtime], stdout=report,
                       cwd=out, check=True, timeout=60)
    check_files(runtime, IMAGES)


def verify(out):
    check_files(out, REPORTS)
    with (out / "sum-methods.tsv").open(encoding="utf-8", newline="") as stream:
        methods = list(csv.DictReader(stream, delimiter="\t"))
    with (out / "sum-sites.tsv").open(encoding="utf-8", newline="") as stream:
        sites = list(csv.DictReader(stream, delimiter="\t"))
    definitions = {(m["definition"], m["closed_method"], m["signature"]) for m in methods}
    for site in sites:
        if site["opcode"] in {"call", "callvirt", "newobj"}:
            key = site["resolved"], site["target"], site["definition_signature"]
            if key not in definitions:
                raise ValueError(f"Missing closed target at {site['caller']} {site['offset']}: {key}")
    print(f"Static .NET {PATCH} Sum: {len(definitions)} closed methods, {len(sites)} metadata sites")
    for site in sites:
        if site["opcode"] == "call" and site["resolved"].startswith("System.Linq.dll!"):
            print(site["caller"], site["method_arguments"], site["offset"], site["operand"],
                  "->", site["resolved"], site["target"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path, help="generate and verify in a new directory")
    mode.add_argument("--verify", type=Path, help="verify saved reports without executing any DLL")
    args = parser.parse_args()
    try:
        if args.out:
            generate(args.out.resolve())
        verify(args.out or args.verify)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Sum IL audit failed: {error}\n")


if __name__ == "__main__":
    main()
