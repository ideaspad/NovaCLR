"""Rebuild the VM literal catalog from the pinned reference pack in an offline temporary project."""
import argparse
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DEST = HERE.parents[2] / "src/vm/typed/literal_catalog.inc"
KINDS = ("text", "enum", "wide", "integral", "primitive")
# Use the reference inventory's pinned SDK and complete FrameworkList digest.
surface = runpy.run_path(str(HERE.parent / "surface/run.py"))


def generate(pack):
    refs, _, _ = surface["inputs"](pack.resolve())
    with tempfile.TemporaryDirectory(prefix="novaclr-literals-") as temp:
        work = Path(temp)
        for file in ("Program.cs", "Literals.csproj"):
            shutil.copyfile(HERE / file, work / file)
        (work / "NuGet.Config").write_text(
            "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
        (work / "global.json").write_text(
            json.dumps({"sdk": {"version": surface["SDK"], "rollForward": "disable"}}), encoding="utf-8")
        subprocess.run(["dotnet", "build", "Literals.csproj", "-c", "Release", "--nologo", "-o", "out",
                        "--configfile", "NuGet.Config", "-m:1", "-p:NuGetAudit=false"],
                       cwd=work, timeout=180, check=True)
        extras = [f"catalog_{kind}.inc" for kind in KINDS]
        subprocess.run(["dotnet", "--fx-version", surface["VERSION"], "out/Literals.dll", refs,
                        "catalog.inc", surface["PACK_HASH"], *extras], cwd=work, timeout=180, check=True)
        return [(work / file).read_bytes() for file in ["catalog.inc", *extras]]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", type=Path, help="Microsoft.NETCore.App.Ref/10.0.14 directory")
    parser.add_argument("--write", action="store_true", help="Replace the generated include, otherwise verify it")
    args = parser.parse_args()
    data = generate(args.pack or surface["default_pack"]())
    targets = [DEST, *(DEST.with_name(f"literal_catalog_{kind}.inc") for kind in KINDS)]
    for target, expected in zip(targets, data, strict=True):
        if target.exists() and target.read_bytes().replace(b"\r\n", b"\n") == expected:
            continue
        if args.write:
            target.write_bytes(expected)
        else:
            raise SystemExit(f"literal catalog mismatch: {target.name}")
