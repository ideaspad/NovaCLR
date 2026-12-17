"""Build four trusted fixtures in isolation. No NovaCLR or patch engine required."""
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(folder, *args):
    subprocess.run(["dotnet", *args], cwd=folder, check=True, timeout=120)


def main():
    source = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="nova-dhe-study-") as directory:
        root = Path(directory)
        sdk = subprocess.check_output(["dotnet", "--version"], cwd=root, text=True).strip()
        print("SDK", sdk, flush=True)
        if not sdk.startswith("10."):
            raise RuntimeError("This reference requires SDK 10")
        build = ["build", "-c", "Release", "--disable-build-servers", "-p:NuGetAudit=false", "-v:q"]
        dlls = []
        for name in ("BASE", "MOVE", "MULTIPLY", "REBIND"):
            folder = root / name
            folder.mkdir()
            for filename in ("Rules.cs", "Rules.csproj"):
                shutil.copyfile(source / "Variant" / filename, folder / filename)
            run(folder, *build, "-p:Variant=" + name)
            dlls.append(str(folder / "bin/Release/net10.0/Rules.dll"))
        study = root / "Study"
        study.mkdir()
        for filename in ("Program.cs", "Study.csproj"):
            shutil.copyfile(source / filename, study / filename)
        run(study, *build)
        run(study, "bin/Release/net10.0/Study.dll", *dlls)


if __name__ == "__main__":
    main()
