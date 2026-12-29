"""Build the three pinned metadata streams used by observed_targets.py.

From the checkout root run with --input PRIOR --runtime FX --out FRESH.
FX is Microsoft.NETCore.App/10.0.14 win-x64. Scan.cs uses PEReader only.
No code from the measured application is loaded into the scanner.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from priority_readonly import CORE_SHA, digest, require, signed
from assign import PACK_VERSION, ROOT, SDK
from instances import SHAPES
from paths import verify_runtime
from report import INPUTS, VB
from scale_meta import CORE


VB_SHA = "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d"
SCANS = {
    "scan.jsonl": INPUTS["scan.jsonl"],
    "shapes.jsonl": SHAPES,
    "caller.jsonl": "b60c7d56939a2f7fa9c80eee3446a1a198392ce1acecac22823be0d180d47b30",
}


def check_images(inputs, runtime):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    for name, expected in ((CORE, CORE_SHA), (VB, VB_SHA)):
        require(digest(runtime / f"{name}.dll") == expected, f"wrong {name} implementation")
    verify_runtime(runtime)


def check_scans(path):
    for name, expected in SCANS.items():
        require(digest(path / name) == expected, f"wrong metadata stream {name}")


def prepare(inputs, runtime, output):
    require(not output.exists(), "output already exists")
    check_images(inputs, runtime)
    runtime = runtime.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        work = Path(temp).resolve()
        out = work / "metadata"
        out.mkdir()
        for name in ("bcl_audit/Scan.cs", "bcl_audit/Scan.csproj", "surface/Signatures.cs"):
            (work / name).parent.mkdir(exist_ok=True)
            shutil.copyfile(ROOT / "tools/compat" / name, work / name)
        (work / "caller").mkdir()
        shutil.copyfile(inputs / "Priority.dll", work / "caller/Priority.dll")
        (work / "NuGet.Config").write_text(
            "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf8")
        (work / "global.json").write_text(
            json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf8")
        env = dict(os.environ, DOTNET_CLI_HOME=str(work), DOTNET_CLI_TELEMETRY_OPTOUT="1",
                   DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1", DOTNET_NOLOGO="1")

        def run(*args):
            subprocess.run(["dotnet", *args], cwd=work, env=env, check=True, timeout=360)

        run("build", "bcl_audit/Scan.csproj", "-m:1", "-c", "Release", "-o", "out",
            "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
        scanner = ("exec", "--fx-version", PACK_VERSION, "out/Scan.dll")
        run(*scanner, runtime, out / "scan.jsonl")
        run(*scanner, runtime, out / "shapes.jsonl", "--instances")
        run(*scanner, "caller", out / "caller.jsonl")
        check_scans(out)
        out.rename(output)
    print("PASS observed target metadata")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("input", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    args = parser.parse_args()
    prepare(args.input, args.runtime, args.out)
