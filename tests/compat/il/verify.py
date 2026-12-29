"""Rebuild the static .NET 10 DLL inventory without executing target methods."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[2] / "tools/compat/il"
PATCHES = ("10.0.10", "10.0.14")


def run(*args, rejection=None):
    result = subprocess.run(
        ["dotnet", *args], capture_output=True, encoding="utf-8", errors="replace", timeout=180
    )
    if rejection is not None:
        if result.returncode != 1 or result.stdout or rejection not in result.stderr:
            raise RuntimeError(f"Expected rejection {rejection!r}, got {result}")
    elif result.returncode:
        raise RuntimeError(f"dotnet failed {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout


def installed_runtime(patch):
    for line in run("--list-runtimes").splitlines():
        if line.startswith(f"Microsoft.NETCore.App {patch} [") and line.endswith("]"):
            return Path(line.split("[", 1)[1][:-1]) / patch
    raise RuntimeError(f"Missing Microsoft.NETCore.App {patch} win-x64")


def build(work, main):
    work.mkdir()
    for path in (SOURCE / "IlInventory.csproj", SOURCE / "Inventory.cs", main):
        shutil.copy2(path, work)
    run("build", work / "IlInventory.csproj", "-c", "Release", "-v", "q", "-p:Platform=AnyCPU")
    return work / "bin/Release/net10.0/IlInventory.dll"


def check_report(report, patch):
    scan = report["scan"]
    il = scan["il"]
    methods = il["bodies"] + sum(scan[key] for key in (
        "zeroRvaAbstract", "zeroRvaExternal", "zeroRvaOther", "nonILWithRva"
    ))
    if methods != scan["tables"]["MethodDef"]:
        raise ValueError("MethodDef partition mismatch")
    ops = il["opCodes"]
    if sum(op["count"] for op in ops.values()) != il["instructions"]:
        raise ValueError("Incorrect instruction total")
    archive = HERE / f"win-x64-{patch}.json"
    if report["patch"] != patch or report != json.loads(archive.read_text(encoding="utf-8")):
        raise ValueError("Rebuilt inventory differs from the pinned DLL set or opcode comparison")
    gaps = [(name, op) for name, op in ops.items() if not op["inScalarDecoder"]]
    print(f"patch={patch} managed={report['managedDlls']} methods={methods} IL={il['bodies']} "
          f"instructions={il['instructions']} observed={len(ops)} outside_scalar={len(gaps)} "
          f"outside_instructions={sum(op['count'] for _, op in gaps)} "
          f"outside_methods={il['outsideScalarMethods']} NovaCLR=NOT_RUN")
    for name, op in sorted(gaps, key=lambda item: -item[1]["count"])[:10]:
        print(f"{name:12} count={op['count']:6} methods={op['methods']:5}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--patch", choices=PATCHES, default="10.0.10")
    parser.add_argument("--runtime", type=Path, help="Microsoft.NETCore.App/<patch> directory")
    args = parser.parse_args()
    runtime = args.runtime or installed_runtime(args.patch)
    with tempfile.TemporaryDirectory(prefix="novaclr-il-") as directory:
        work = Path(directory)
        decoder = build(work / "decoder", HERE / "DecoderTests.cs")
        print(run(decoder).strip())
        tool = build(work / "inventory", SOURCE / "Program.cs")
        invalid = work / "invalid"
        invalid.mkdir()
        version = invalid / ".version"
        other_patch = next(patch for patch in PATCHES if patch != args.patch)
        version.write_text(f"test\n{other_patch}\n", encoding="utf-8")
        command = (tool, "--patch", args.patch)
        run(tool, "--patch", "10.0.99", invalid, rejection="Usage: IlInventory")
        run(*command, invalid, rejection=f"Expected Microsoft.NETCore.App {args.patch}")
        shutil.copy2(runtime / ".version", invalid)
        shutil.copy2(runtime / "Microsoft.NETCore.App.deps.json", invalid)
        run(*command, invalid, rejection="DLL set differs")
        print("Unknown patch, mismatched version and incomplete runtime rejected")
        check_report(json.loads(run(*command, runtime)), args.patch)


if __name__ == "__main__":
    main()
