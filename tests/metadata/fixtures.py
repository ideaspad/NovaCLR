"""python tests/metadata/fixtures.py OUT builds TASK-003 fixtures with .NET SDK 10.

Each OUT/<variant>/ contains Probe.dll and expected.tsv. Only the independent
metadata reader runs. Build failures or unexpected observations exit nonzero.
"""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
PROBE = HERE.parents[1] / "docs/examples/Probe"


def variants(source: bytes) -> dict[str, bytes]:
    # Keep the original bytes (including line endings) for the reference hash.
    declaration = b"    public static int Clamp(int x, int top)"
    following = b"    public static int ViaExtension("
    if source.count(declaration) != 1 or source.count(following) != 1:
        raise ValueError("Probe source changed; review overload insertion points")
    newline = b"\r\n" if b"\r\n" in source else b"\n"
    overload = b"    public static int Clamp(int x) => x;" + newline * 2
    return {
        "original": source,
        "before": source.replace(declaration, overload + declaration),
        "after": source.replace(following, overload + following),
        "renamed": source.replace(b"Clamp(", b"Rebound("),
    }


def build_projects(root: Path, projects: dict[str, Path]) -> None:
    """Compile isolated projects together, preserving their original DLL names."""
    sdk = subprocess.check_output(
        ["dotnet", "--version"], cwd=root, text=True, timeout=30,
    ).strip()
    print("SDK", sdk, flush=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Fixtures require .NET SDK 10")
    folders = []
    for variant, project in projects.items():
        shutil.copyfile(project, root / variant / project.name)
        folders.append(f'<Folder Name="/{variant}/">'
                       f'<Project Path="{variant}/{project.name}" /></Folder>')
    (root / "Fixtures.slnx").write_text(
        "<Solution>" + "".join(folders) + "</Solution>", encoding="utf-8",
    )
    # vcvars64.bat sets Platform=x64 for native builds. This solution has
    # only Any CPU configurations, and its DLL paths must be stable.
    managed_env = {name: value for name, value in os.environ.items()
                   if name.upper() not in {"PLATFORM", "LIB"}}
    subprocess.run(
        ["dotnet", "build", "Fixtures.slnx", "-c", "Release", "-p:NuGetAudit=false",
         "--disable-build-servers", "-v:q"],
        cwd=root, check=True, timeout=240, env=managed_env,
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    out = parser.parse_args().out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="probe-", dir=out) as temp:
        root = Path(temp)
        oracle = HERE / "oracle"
        (root / "oracle").mkdir()
        shutil.copyfile(oracle / "Program.cs", root / "oracle/Program.cs")
        projects = {"oracle": oracle / "Oracle.csproj"}
        sources = variants((PROBE / "Program.cs").read_bytes())
        for variant, source in sources.items():
            (root / variant).mkdir()
            (root / variant / "Program.cs").write_bytes(source)
            projects[variant] = PROBE / "Probe.csproj"
        build_projects(root, projects)
        for variant in sources:
            folder = root / variant
            shutil.copyfile(folder / "bin/Release/net10.0/Probe.dll", folder / "Probe.dll")
        reader = root / "oracle/bin/Release/net10.0/Oracle.dll"
        subprocess.run(["dotnet", reader, root], cwd=root, check=True, timeout=30)
        for variant in sources:
            target = out / variant
            target.mkdir(exist_ok=True)
            for name in ("Probe.dll", "expected.tsv"):
                shutil.copyfile(root / variant / name, target / name)


if __name__ == "__main__":
    main()
