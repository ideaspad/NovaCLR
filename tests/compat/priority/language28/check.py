"""Run isolated C# 14 feature combinations on both interpreters and .NET 10."""
import argparse
import importlib.util
from pathlib import Path
import shutil
import tempfile

HERE = Path(__file__).resolve().parent
PRIORITY = HERE.parent
spec = importlib.util.spec_from_file_location("priority", PRIORITY / "verify.py")
priority = importlib.util.module_from_spec(spec)
spec.loader.exec_module(priority)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("native", "plain"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    hosts = [path.resolve(strict=True) for path in (args.native, args.plain)]
    if hosts[0].samefile(hosts[1]):
        raise ValueError("expected two distinct hosts")
    if args.output:
        base = args.output.resolve()
        base.mkdir(parents=True)
    else:
        base = Path(tempfile.mkdtemp(prefix="novaclr-language28-")).resolve()
        print("Test directory", base, flush=True)
    previous = None
    for name, optimize in (("unoptimized", "false"), ("optimized", "true")):
        work = base / name
        project = base / (name + "-project")
        work.mkdir()
        project.mkdir(parents=True)
        for source in ("Combined.cs", "Streams.cs", "Cross31.cs"):
            shutil.copy2(HERE / source, project)
        shutil.copy2(PRIORITY / "Priority.csproj", project)
        shutil.copytree(PRIORITY / "oracle", project / "oracle",
                        ignore=shutil.ignore_patterns("obj", "bin", "__pycache__"))
        (project / "Directory.Build.targets").write_text(
            f"<Project><PropertyGroup><Optimize>{optimize}</Optimize></PropertyGroup></Project>",
            encoding="utf-8")
        priority.HERE = project
        priority.verify(work, *hosts)
        rows = (work / "cases.tsv").read_bytes()
        if len(rows.splitlines()) != 14 or (previous is not None and rows != previous):
            raise RuntimeError("unexpected combination results")
        previous = rows
    if (base / "optimized/Priority.dll").read_bytes() == (base / "unoptimized/Priority.dll").read_bytes():
        raise RuntimeError("optimization variants did not change the image")
    if not args.output:
        shutil.rmtree(base)


if __name__ == "__main__":
    main()

